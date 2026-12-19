#include "synth.hpp"

namespace tank {
namespace {
using Patch = SynthPatch;
struct Voicing {
    int bass;
    std::array<int, 5> strings;
    // A five-note melodic window. The middle voices include passing tones.
    std::array<int, 5> melody;
};
constexpr Voicing minor{26, {45, 50, 53, 60, 64}, {57, 62, 64, 65, 69}};
constexpr Voicing amber{34, {41, 50, 57, 62, 65}, {58, 62, 65, 69, 72}};
constexpr Voicing minorIV{31, {46, 53, 57, 62, 65}, {58, 62, 65, 67, 69}};
constexpr Voicing suspended{33, {45, 52, 57, 62, 64}, {57, 62, 64, 69, 74}};
constexpr Voicing major{26, {45, 54, 57, 61, 64}, {57, 62, 64, 66, 69}};
constexpr Voicing relative{35, {42, 50, 57, 61, 66}, {59, 62, 64, 66, 69}};
constexpr Voicing forest{31, {50, 54, 57, 59, 62}, {59, 62, 66, 67, 69}};
constexpr Voicing ice{38, {50, 57, 61, 64, 68}, {62, 66, 68, 69, 76}};
constexpr Voicing ash{27, {46, 51, 55, 58, 62}, {58, 62, 63, 67, 70}};
constexpr Voicing dusk{29, {48, 52, 57, 60, 67}, {57, 60, 64, 67, 69}};
constexpr Voicing sea{36, {48, 52, 55, 59, 62}, {60, 62, 64, 67, 71}};
constexpr Voicing hollow{26, {45, 50, 57, 62, 64}, {57, 62, 64, 69, 74}};
struct Habitat {
    std::array<Voicing, 4> harmony;
    Patch signature;
    float pace;
};
constexpr std::array<Habitat, 9> habitats{{
    {{minor, amber, minorIV, hollow}, Patch::Solitude, 1.f},
    {{ice, major, relative, suspended}, Patch::Prism, 1.1f},
    {{hollow, ash, minor, amber}, Patch::Faultline, .97f},
    {{minor, minorIV, dusk, suspended}, Patch::Cathedral, 1.16f},
    {{major, forest, relative, suspended}, Patch::Afterglow, .77f},
    {{forest, minor, sea, suspended}, Patch::Mirage, .94f},
    {{minor, amber, hollow, dusk}, Patch::Elegy, 1.32f},
    {{relative, forest, suspended, major}, Patch::Velvet, .88f},
    {{sea, suspended, minor, forest}, Patch::Glint, .86f},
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
    return {x * std::sqrt(1.f - pan), x * std::sqrt(1.f + pan)};
}
} // namespace

SoundscapeEngine::Synthesizer::Synthesizer(float rate)
    : sr(rate), delay(size_t(rate) + 1), leftLag(size_t(.6414f * rate)), rightLag(size_t(.839f * rate)) {}

float SoundscapeEngine::Synthesizer::random() {
    rng = rng * 1664525u + 1013904223u;
    return float(rng >> 8) * (1.f / 16777216.f);
}

// Polynomial band-limited step around the discontinuity of a sawtooth.
float SoundscapeEngine::Synthesizer::Osc::saw(float increment) {
    phase += increment;
    if (phase >= 1.f)
        phase -= 1.f;
    float x = 2.f * phase - 1.f;
    if (phase < increment) {
        float d = 1.f - phase / increment;
        x += d * d;
    } else if (phase > 1.f - increment) {
        float d = 1.f + (phase - 1.f) / increment;
        x -= d * d;
    }
    return x;
}

// Use the same eight-second, interruptible morph as the reverb. Each room
// weight describes a deviation from the Deep, even during a second switch.
void SoundscapeEngine::Synthesizer::tune(std::span<const float, soundBiomeCount - 1> room, V2 rush) {
    schoolRush = rush;
    static constexpr std::array<Timbre, habitats.size()> colours{{
        // cutoff ratio, filter Q, pure fundamental mix, delay feedback
        {.91f, .78f, .12f, .36f},  // Deep
        {1.16f, .77f, .26f, .42f}, // Vault
        {.44f, 1.26f, .04f, .28f}, // Spires
        {.73f, .96f, .10f, .48f},  // Lair
        {1.32f, .64f, .46f, .22f}, // Reef
        {1.04f, .71f, .29f, .30f}, // Kelp
        {.63f, .88f, .13f, .45f},  // Whale Fall
        {1.18f, .66f, .38f, .26f}, // Roots
        {1.22f, .71f, .31f, .34f}, // Tide
    }};
    const auto &base = colours.front();
    timbre = base;
    for (size_t i = 0; i < room.size(); ++i) {
        const auto &c = colours[i + 1];
        timbre.cutoff += room[i] * (c.cutoff - base.cutoff);
        timbre.resonance += room[i] * (c.resonance - base.resonance);
        timbre.purity += room[i] * (c.purity - base.purity);
        timbre.echo += room[i] * (c.echo - base.echo);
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
    lastDetail = lastLead = -1;
    changeChord(0);
    lastChord = -1;
    chordTimer = std::max(chordTimer, 22.f);
    targetSpace = 1.f;
    phraseTimer = 9.f + random() * 3.f;
    detailTimer = 4.5f + random() * 1.5f;
    haloTimer = 0;
    previewTime.fill(0);
}

void SoundscapeEngine::Synthesizer::changeChord(int next) {
    lastChord = chord;
    chord = next;
    const auto &place = habitats[biome];
    const auto &voicing = place.harmony[chord];
    chordTimer = (17.f + random() * 13.f) * place.pace;
    if (random() < .16f)
        chordTimer *= 1.7f; // Occasionally let the water stand still.
    // Let the pad recede for a chord or two, leaving a much quieter
    // background for the next answer.
    targetSpace = random() < .24f ? .42f + .2f * random() : .88f + .15f * random();
    bassTarget = hz(voicing.bass) / sr;
    if (!bassStep)
        bassStep = bassTarget;
    // Keep common notes and all their oscillator/filter history. New pitches
    // take free slots first, then the quietest release if changes come rapidly.
    for (auto &tone : tones)
        tone.held =
            std::find(voicing.strings.begin(), voicing.strings.end(), tone.midi) != voicing.strings.end();
    for (int midi : voicing.strings) {
        Tone *slot = nullptr;
        for (auto &tone : tones) {
            if (tone.midi == midi) {
                slot = nullptr;
                break;
            }
            if (!tone.held && (!slot || tone.gain < slot->gain))
                slot = &tone;
        }
        if (!slot)
            continue;
        *slot = {};
        slot->held = true;
        slot->midi = midi;
        slot->freq = hz(midi);
        slot->attack = 2.8f + random() * 3.6f;
        for (int k = -1; k <= 1; ++k) {
            auto &s = slot->strings[k + 1];
            s.a.phase = random();
            s.b.phase = random();
            s.offset = random();
            s.speed = .032f + .055f * random();
            s.pan = .71f * k;
        }
    }
}

void SoundscapeEngine::Synthesizer::conduct() {
    constexpr float block = 128.f;
    float dt = block / sr;
    haloTimer = std::max(0.f, haloTimer - dt);
    if ((chordTimer -= dt) <= 0) {
        int next = (chord + 1) % 4;
        if (random() < .46f) {
            int candidate = int(4 * random());
            if (candidate != chord && candidate != lastChord)
                next = candidate;
        }
        changeChord(next);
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
        play(winner, (random() - .5f) * (lead ? .52f : 1.12f), .84f + .16f * random(), false);
        return true;
    };
    phraseTimer -= dt;
    detailTimer -= dt;
    float pace = habitats[biome].pace;
    // A long glissando gets the room to itself. Defer near a cadence so its
    // last note doesn't hang over an incompatible change.
    if (phraseTimer <= 0) {
        if (chordTimer < 10.f)
            phraseTimer = chordTimer + 1.4f;
        else if (choose(true, lastLead)) {
            phraseTimer = (21.f + random() * 16.f) * pace;
            detailTimer = std::max(detailTimer, 12.f);
        } else
            phraseTimer = 3.f;
    }
    if (detailTimer <= 0) {
        if (chordTimer < 5.5f)
            detailTimer = chordTimer + 2.2f;
        else if (choose(false, lastDetail)) {
            detailTimer = (12.f + random() * 10.f) * pace;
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
            if (haloTimer > 0)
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
        // Preserve long solos under a burst of taps. Reuse the oldest tail
        // of a short figure before dropping a user event.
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
    g.velocity = level * (patch == Patch::Cathedral ? .66f : 1.f);
    g.release = 1.f;
    const auto &v = habitats[biome].harmony[chord];
    float rate = .86f + .27f * random();
    auto note = [&](float onset, int index, float strength, int transpose = 0) {
        g.notes[g.count++] = {onset * rate, float(v.melody[index] + transpose), strength,
                              .17f + .25f * random()};
    };
    if (synthCatalog[size_t(patch)].swellColumn) {
        // The same contour comes back against another harmony. Keep its
        // characteristic long first note and a late, slightly bent answer.
        constexpr int shapes[][4] = {{4, 2, 3, -1}, {1, 3, 2, 0}, {2, 1, 0, -1}, {0, 2, 4, 3}, {3, 4, 2, 1}};
        int shape = preview ? int(random() * 5) : motif;
        if (!preview)
            motif = motif == 0 ? 1 + int(random() * 4) : (random() < .57f ? 0 : 1 + int(random() * 4));
        if (patch == Patch::Glint) {
            // Accelerate through a turn, then stretch the return. The notes
            // come from the current chord so the contour can change key.
            constexpr int arcs[][7] = {{0, 1, 2, 4, 3, 2, 0}, {4, 2, 1, 0, 1, 3, 4}, {1, 2, 4, 3, 1, 0, 2}};
            constexpr float times[] = {0.f, 1.64f, 2.60f, 3.23f, 3.96f, 5.11f, 6.85f};
            for (int i = 0; i < 7; ++i)
                note(times[i], arcs[shape % 3][i], .82f - .07f * std::abs(i - 3));
        } else {
            int shift = patch == Patch::Faultline                            ? -24
                        : patch == Patch::Elegy || patch == Patch::Cathedral ? -12
                                                                             : 0;
            float timing[] = {0, 2.55f + random(), 4.33f + random() * .55f, 6.27f + random() * .7f};
            for (int i = 0; i < 4 && shapes[shape][i] >= 0; i++)
                note(timing[i], shapes[shape][i], (i % 2 ? .49f : .83f) + .16f * random(), shift);
        }
        g.duration = g.notes[g.count - 1].start + 5.8f;
        g.frequency = hz(g.notes[0].midi - .72f);
        for (auto &o : g.osc)
            o.phase = random();
        return;
    }
    int k = int(random() * 3);
    switch (patch) {
    case Patch::Prism:
        note(0, 1, .26f, 12);
        note(2.07f, k + 1, .18f, 12);
        note(3.6f, 4, .19f);
        break;
    case Patch::Afterglow: {
        constexpr int patterns[][8] = {
            {0, 2, 4, 3, 1, 2, 4, 2}, {4, 1, 2, 0, 3, 4, 2, 1}, {1, 3, 4, 2, 3, 1, 0, 2}};
        for (int i = 0; i < 8; i++)
            note(.51f * i + .067f * (i % 2), patterns[k][i], (.36f - .022f * i) * (i % 2 ? .72f : 1.f));
        break;
    }
    case Patch::Pearls:
        note(0, k, .38f);
        note(.71f + random() * .48f, 4, .28f);
        if (random() < .68f)
            note(2.3f, 1, .21f);
        break;
    case Patch::Velvet:
        note(0, 0, .38f);
        note(.047f + random() * .052f, k == 0 ? 2 : 3, .29f);
        note(1.55f, 4, .31f);
        note(2.29f, k + 1, .21f);
        if (k != 1) {
            note(4.65f, 1, .34f);
            note(4.79f, k == 0 ? 3 : 4, .17f);
        }
        break;
    case Patch::Rain: {
        float onset = 0;
        for (int i = 0; i < 6; i++) {
            note(onset, int(random() * 5), .08f + .16f * random(), i % 2 ? 12 : 0);
            onset += .17f + random() * .75f;
        }
        break;
    }
    case Patch::GlassPulse:
        note(0, k + 1, .72f, 12);
        break;
    case Patch::FeedingBloom:
        // Put the answer above the sustained chord so a feed can be
        // distinguished from a change in the pad, even on small speakers.
        note(0, 0, .84f, 12);
        note(.13f, 2, .62f, 12);
        note(.32f, 4, .47f, 12);
        break;
    case Patch::Halo:
        note(0, size > 1 ? 0 : 2, .51f, -12);
        note(.31f, 4, .22f);
        break;
    default:
        note(0, k + 2, .30f, biome == 6 ? 0 : 12);
        note(1.62f + random() * .68f, 1, .21f);
        break;
    }
    float tail = 10.f;
    if (patch == Patch::GlassPulse)
        tail = 1.7f;
    else if (patch == Patch::Rain || patch == Patch::Afterglow)
        tail = 3.f;
    else if (patch == Patch::FeedingBloom)
        tail = 4.f;
    g.duration = g.notes[g.count - 1].start + tail;
    for (int i = 0; i < g.count; i++)
        g.notes[i].frequency = hz(g.notes[i].midi);
}

// Short figures use damped FM pairs, with a faster transient than the
// fundamental. The split partials keep beating after the modulator fades.
static float keyTone(Patch patch, float t, float freq) {
    float attack = .071f, decay = .44f, index = 1.f, speed = 1.82f, ratio = 2.007f, split = .0025f;
    switch (patch) {
    case Patch::Pearls:
        attack = .008f;
        decay = 2.6f;
        speed = 19.f;
        ratio = 3.98f;
        index = 1.48f;
        break;
    case Patch::Velvet:
        attack = .024f;
        decay = .72f;
        speed = 14.f;
        ratio = 2.014f;
        index = 1.12f;
        break;
    case Patch::Prism:
        attack = .32f;
        decay = .33f;
        speed = .7f;
        ratio = 3.006f;
        index = .63f;
        split = .004f;
        break;
    case Patch::GlassPulse:
        attack = .003f;
        decay = 4.3f;
        speed = 22.f;
        ratio = 2.71f;
        index = .8f;
        break;
    case Patch::FeedingBloom:
        attack = .011f;
        decay = 1.85f;
        speed = 7.f;
        ratio = 2.003f;
        break;
    case Patch::Halo:
        attack = .26f;
        decay = .49f;
        speed = .88f;
        ratio = 1.5f;
        index = 1.7f;
        break;
    case Patch::Rain:
        attack = .006f;
        decay = 3.71f;
        speed = 21.f;
        ratio = 1.98f;
        index = 1.45f;
        break;
    default:
        break;
    }
    float p = freq * t + .008f * wave(t * 2.5f) + .05f * (1 - decayExp(t * 60));
    float mod = index * decayExp(t * speed) * wave(p * ratio);
    float tone = .77f * std::sin(2 * pi * p + mod) + .23f * wave(p * (1 + split)) +
                 .2f * decayExp(t * 3.7f) * wave(3.01f * p);
    if (patch == Patch::Velvet)
        tone *= .94f + .09f * wave(t * 3.42f) * rise(t * 4.f);
    return tone * rise(t / attack) * decayExp(t * decay);
}

float SoundscapeEngine::Synthesizer::Gesture::play(float sr, bool control, const Timbre &tone) {
    float t = float(age++) / sr;
    if (t >= duration || release <= 0) {
        patch = Patch::Count;
        return 0;
    }
    float level = velocity * rise(release);
    if (patch == Patch::Afterglow) {
        // Monophonic sequencer. Close the filter and VCA before the next
        // step, leaving the stereo delay to overlap the individual notes.
        if (index + 1 < count && t >= notes[index + 1].start)
            ++index;
        const Note &key = notes[index];
        float dt = t - key.start;
        float remaining = index + 1 < count ? notes[index + 1].start - t : 1.f;
        float step = key.frequency / sr;
        float source = osc[0].saw(step) + .6f * osc[1].saw(step * 1.003f) + .39f * osc[2].saw(step * .5f);
        float lp, bp, hp;
        filter.stepControl(source, (380 + 2400 * decayExp(dt * 7)) * tone.cutoff, tone.resonance + .14f, sr,
                           control, lp, bp, hp);
        return level * key.strength * lp * rise(dt / .018f) * rise(remaining / .075f) * decayExp(3.f * dt);
    }
    if (!synthCatalog[size_t(patch)].swellColumn) {
        float x = 0;
        for (int i = 0; i < count && notes[i].start <= t; i++)
            x += notes[i].strength * keyTone(patch, t - notes[i].start, notes[i].frequency);
        if (patch == Patch::FeedingBloom && t < .125f) {
            // A single chirping droplet settles on the upper partial of the
            // first key. Integrate its frequency ramp to keep phase continuous.
            float u = t / .125f;
            float p = notes[0].frequency * t * (.71f + .645f * u);
            x += 1.24f * wave(p) * rise(u / .13f) * rise((1.f - u) / .81f);
        }
        float lp, bp, hp;
        float cutoff = patch == Patch::FeedingBloom ? 4300.f : 3300.f;
        colour.stepControl(x, cutoff * tone.cutoff, .71f, sr, control, lp, bp, hp);
        return lp * level * rise((duration - t) * 2);
    }
    if (index + 1 < count && t >= notes[index + 1].start)
        ++index;
    const Note &n = notes[index];
    float dt = t - n.start;
    float env = rise(t / (patch == Patch::Cathedral ? 1.9f : .59f)) * rise((duration - t) / 3.f);
    if (control || age == 1) {
        float previous = index ? notes[index - 1].midi : n.midi - .72f;
        float pitch = mix(previous, n.midi, rise(dt / n.slide));
        float vibrato = (patch == Patch::Elegy ? .19f : .098f) * (1.f - .45f * tone.purity);
        pitch += vibrato * rise(dt / 1.63f) * wave(4.63f * t + .18f * wave(.62f * t)) +
                 .035f * wave(.85f * t) - .19f * rise((t - duration + 3) * .5f);
        frequency = hz(pitch);
        pressure = mix(index ? notes[index - 1].strength : 0, n.strength, rise(dt / .41f));
        brightness =
            env * pressure * (.75f + .25f * wave(.22f * t - .11f)) * (1 - .45f * rise((dt - .7f) / 2.6f));
    }
    float step = frequency / sr;
    phase += step;
    if (phase >= 1.f)
        phase -= 1.f;
    float core = wave(phase);
    float saw = osc[0].saw(step * .9976f) + osc[1].saw(step) + osc[2].saw(step * 1.0023f);
    float lp, bp, hp, l2, b2, h2;
    float x;
    bool tick = control || age == 1;
    switch (patch) {
    case Patch::Glint: {
        float swell = .5f + .5f * wave(.36f * t);
        x = .47f * core + .24f * wave(2 * phase + .11f * swell * wave(3 * phase)) +
            (.04f + .16f * brightness) * wave(4 * phase + .28f * swell);
        break;
    }
    case Patch::Vesper:
        x = .51f * core + (.08f + .25f * brightness) * wave(phase * 2 + .068f * wave(t * .39f)) +
            .09f * wave(phase * 3) + .1f * wave(osc[0].phase);
        break;
    case Patch::Mirage:
        filter.stepControl(saw, frequency * 3.1f, 3.f, sr, tick, lp, bp, hp);
        x = .48f * std::sin(2 * pi * phase + (.18f + .57f * brightness) * wave(phase * 2)) + .31f * bp +
            .13f * wave(phase * 2);
        break;
    case Patch::Cathedral: {
        float vowel = rise(.5f + .46f * wave(.112f * t - .16f));
        filter.stepControl(saw, 370 + 420 * vowel, 4.f, sr, tick, lp, bp, hp);
        formant.stepControl(saw, 880 + 360 * vowel, 6.f, sr, tick, l2, b2, h2);
        x = .34f * core + .57f * bp + .39f * b2 + .12f * lp;
        break;
    }
    case Patch::Faultline:
        filter.stepControl(saw, (170 + 630 * brightness) * (.5f + .5f * tone.cutoff), 1.22f + tone.resonance,
                           sr, tick, lp, bp, hp);
        x = .53f * std::tanh(.72f * lp + 1.2f * bp) + .36f * core;
        break;
    case Patch::Elegy:
        filter.stepControl(saw, 335 + 800 * brightness, .83f, sr, tick, lp, bp, hp);
        formant.stepControl(saw, 470 + 40 * brightness, 3.3f, sr, tick, l2, b2, h2);
        x = .23f * core - .36f * lp - .18f * b2 + .07f * wave(phase * 3);
        break;
    default:
        // Pressure opens the resonant brass filter, with a late vibrato.
        filter.stepControl(saw, 400 + frequency * .55f + 2100 * brightness * brightness,
                           .88f + .4f * brightness, sr, tick, lp, bp, hp);
        x = .29f * core - .38f * lp * (.42f + .8f * brightness);
        break;
    }
    // The coastal lead can open up without becoming brittle. Keep each
    // instrument's own formants, but bring the clean oscillator forward.
    // Keep the resonant peak close to the fundamental in dark rooms,
    // where the upper partials should disappear into the background.
    float cutoff = (970 + 1.2f * frequency + 1700 * brightness) * tone.cutoff * tone.cutoff;
    cutoff = std::max(1.24f * frequency, cutoff);
    colour.stepControl(mix(x, .54f * core, tone.purity), cutoff, tone.resonance, sr, tick, lp, bp, hp);
    return lp * env * level;
}

V2 SoundscapeEngine::Synthesizer::pad(bool control, float current, float calm) {
    V2 result{};
    // Keep the clock in double precision so a tank left running overnight
    // still moves smoothly.
    if (control) {
        double t = double(frame) / sr;
        swell = .75f + .21f * std::sin(2 * pi * .045 * t - 1) + .105f * std::sin(2 * pi * .081 * t);
        glow = .72f + .22f * calm + .1f * current;
        float breathe = .5f + .5f * std::sin(2 * pi * .054 * t - 1.f);
        glow *= .2f + .8f * breathe * breathe;
        float passing = .5f * (schoolRush.x + schoolRush.y);
        swell *= 1.f + .32f * passing;
        glow += .64f * passing;
        hazeGain = .39f + .18f * std::sin(2 * pi * .09 * t);
        airL.setParams(620 + 370 * std::sin(.32 * t) + 180 * std::sin(1.27 * t), 1.18f, sr);
        airR.setParams(660 + 320 * std::sin(.37 * t + .75) + 170 * std::sin(1.14 * t), 1.18f, sr);
        bassFilter.setParams(65 + (120 + 78 * std::sin(.81 * t)) * timbre.cutoff, timbre.resonance, sr);
        for (auto &tone : tones) {
            if (!tone.midi)
                continue;
            for (auto &s : tone.strings) {
                float movement = .5f + .5f * std::sin(2 * pi * (s.speed * t + s.offset));
                float drift = .0012f * std::sin(2 * pi * (.18 * t + s.offset)) +
                              .0008f * std::sin(2 * pi * (.57 * t + 3 * s.offset));
                s.step = tone.freq / sr * (1 + .0047f * s.pan + drift);
                s.level = .7f + .3f * movement;
                float fc = 260 + tone.freq * .58f + rise(tone.gain) * (480 * movement + 1250 * glow);
                s.low.setParams(std::max(1.24f * tone.freq, fc * timbre.cutoff), timbre.resonance, sr);
                s.high.setParams(120, .75f, sr);
            }
        }
    }
    space += (targetSpace - space) * (.32f / sr);
    float lp, bp, hp;
    for (auto &tone : tones) {
        if (!tone.midi)
            continue;
        tone.gain = clamp(tone.gain + (tone.held ? 1.f / tone.attack : -.20f) / sr);
        if (tone.gain == 0) {
            tone.midi = 0;
            continue;
        }
        float amplitude = .168f * space * swell * rise(tone.gain) * levels[0];
        for (auto &s : tone.strings) {
            if (s.step == 0)
                continue;
            float x = s.a.saw(s.step) + .35f * s.b.saw(s.step * 2.001f);
            s.low.stepPrepared(x, lp, bp, hp);
            float y = lp;
            s.high.stepPrepared(y, lp, bp, hp);
            result += panStereo((y - lp) * amplitude * s.level, s.pan);
        }
    }
    // Move the string section as a whole while the bass stays centred.
    float balance = .32f * (schoolRush.y - schoolRush.x);
    result.x *= 1.f - balance;
    result.y *= 1.f + balance;
    bassStep += (bassTarget - bassStep) * (4.f / sr);
    sub.saw(bassStep);
    bassFilter.stepPrepared(octave.saw(bassStep * 2.0007f), lp, bp, hp);
    float bottom = .35f * (.32f + .68f * space) * levels[1] *
                   (.56f * wave(sub.phase) + .35f * wave(sub.phase * 2) + .5f * lp);
    result += V2{bottom, bottom};
    // Keep the score independent of the number of noise samples consumed.
    auto noise = [&] {
        noiseState = noiseState * 1664525u + 1013904223u;
        return float(noiseState >> 8) / 16777216.f - .5f;
    };
    airL.stepPrepared(noise(), lp, bp, hp);
    result.x += levels[2] * bp * (hazeGain + .63f * schoolRush.x);
    airR.stepPrepared(noise(), lp, bp, hp);
    result.y += levels[2] * bp * (hazeGain + .63f * schoolRush.y);
    return result;
}

// Read two short, oppositely moving taps from the same memory as the long
// ping-pong echoes. Only the long taps feed back, so widening a lead cannot
// lengthen its tail or destabilise the room.
V2 SoundscapeEngine::Synthesizer::chorus() {
    chorusPhase += .217f / sr;
    if (chorusPhase >= 1.f)
        chorusPhase -= 1.f;
    float sweep = .0018f * wave(chorusPhase);
    auto tap = [&](float seconds) {
        float offset = seconds * sr;
        size_t whole = size_t(offset);
        if (validDelay <= whole)
            return V2{};
        size_t i = (write + delay.size() - whole) % delay.size();
        return mix(delay[i], delay[i == 0 ? delay.size() - 1 : i - 1], offset - whole);
    };
    return {tap(.017f + sweep).x, tap(.022f - sweep).y};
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
    V2 dry = pad(control, current, calm);
    V2 wet = dry * .63f, feedback{};
    for (auto &g : gestures) {
        if (g.patch == Patch::Count)
            continue;
        bool lead = synthCatalog[size_t(g.patch)].swellColumn;
        bool immediate = g.preview || g.patch >= Patch::GlassPulse;
        if (!g.preview && (!(switches & soundClassBit(g.patch)) || g.biome != biome))
            g.release -= (g.biome == biome ? 2.f : .28f) / sr;
        float pan = g.pan;
        if (!immediate && g.patch == Patch::Glint)
            pan += .42f * (schoolRush.y - schoolRush.x);
        if (!immediate && !lead)
            pan += .29f * wave(.16f * g.age / sr);
        bool feed = g.patch == Patch::FeedingBloom;
        float x = g.play(sr, control, timbre) * (immediate ? quick : gain * startup);
        V2 voice = panStereo(x, pan);
        dry += voice * (feed ? .98f : lead ? .54f : .64f);
        wet += voice * (feed ? .63f : lead ? .56f : .70f);
        feedback += voice * (feed ? .42f : lead ? .50f : .92f);
    }
    float echoGain = std::max(gain, quick);
    dry += chorus() * (.18f * echoGain);
    V2 tap = {validDelay >= leftLag ? delay[(write + delay.size() - leftLag) % delay.size()].y : 0.f,
              validDelay >= rightLag ? delay[(write + delay.size() - rightLag) % delay.size()].x : 0.f};
    validDelay = std::min(validDelay + 1, delay.size());
    echoes += (tap - echoes) * .41f;
    delay[write] = feedback + echoes * timbre.echo;
    write = (write + 1) % delay.size();
    dry += echoes * (.27f * echoGain);
    wet += echoes * (.44f * echoGain);
    constexpr float trim = .054f;
    left += trim * dry.x;
    right += trim * dry.y;
    sendL += trim * wet.x;
    sendR += trim * wet.y;
    if (!selected && gain == 0) {
        // Don't replay a suspended tail the next time this theme is selected.
        for (auto &g : gestures)
            g.patch = Patch::Count;
        previewTime.fill(0);
        levels.fill(0);
        validDelay = 0;
        echoes = {};
    }
    ++frame;
}
} // namespace tank
