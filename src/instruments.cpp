#include "audio.hpp"

namespace tank {
namespace {
float ease(float x) {
    x = clamp(x);
    return x * x * (3.f - 2.f * x);
}

struct ChimeMaterial {
    float root, decay, split, overtone, brightness, gain;
};
constexpr ChimeMaterial materials[] = {
    {220.f, 5.2f, 0.f, 2.05f, .47f, .106f},    // Hollow bamboo
    {369.99f, 2.2f, .004f, 2.38f, .23f, .081f}, // Glass
    {293.66f, 1.4f, .002f, 2.76f, .36f, .070f}, // Bronze
};

struct Call {
    float seconds, pitch, firstFormant, secondFormant, air;
    std::array<float, 5> contour; // Pitch ratios at the start, quarters and end.
};
constexpr std::array<Call, 6> calls{{
    {10.f, 120, 350, 735, .036f, {1, 1.54f, 1.8f, 1.43f, .91f}},      // high arch
    {13.f, 86, 235, 495, .070f, {1.5f, 1.32f, 1.05f, .82f, .74f}},    // long descent
    {8.f, 154, 450, 920, .025f, {.78f, .87f, 1.2f, 1.68f, 1.58f}},    // rising whistle
    {12.f, 110, 315, 665, .055f, {1.3f, .9f, .72f, 1.24f, .94f}},     // two breaths
    {9.f, 93, 245, 570, .085f, {.90f, 1.07f, .99f, 1.04f, .86f}},     // gravelly moan
    {11.f, 143, 410, 840, .044f, {.92f, 1.34f, 1.12f, 1.66f, 1.10f}}, // double crest
}};

struct ArmonicaBiome {
    std::array<float, 8> scale; // Register voiced for each habitat
    float modeRatio;            // Inharmonic (3,0) glass rim mode (~2.42 smoked .. 2.64 polar crystal)
    float sheen;                // Upper crystal overtone and halo prominence
    float bodyCut;              // Warmth low-pass cutoff Hz
    float bloom;                // Wet-finger onset bloom time (seconds)
    float spacing;              // Stagger between successive bowl entries (seconds)
    float hold;                 // Fingertip contact sustain per bowl (seconds)
    float ring;                 // Free crystal ring-out after fingertip lifts (seconds)
    float spindleHz;            // Rotating spindle rate (Hz)
};
constexpr std::array<ArmonicaBiome, soundBiomeCount> armonicaBiomes{{
    // 0: Luminous Deep — eerie D Hirajoshi bioluminescent clusters
    {{293.66f, 329.63f, 349.23f, 440.00f, 466.16f, 587.33f, 659.25f, 698.46f},
     2.58f, .40f, 2600.f, 1.25f, 1.40f, 3.3f, 4.1f, 1.32f},
    // 1: Subglacial Vault — soaring D Lydian / pentatonic polar crystal cathedral
    {{440.00f, 493.88f, 554.37f, 587.33f, 659.25f, 739.99f, 880.00f, 987.77f},
     2.64f, .54f, 4200.f, 1.30f, 1.45f, 3.5f, 4.4f, 1.25f},
    // 2: Sulphur Spires — brooding low D Hirajoshi / Phrygian smoked mineral glass
    {{220.00f, 233.08f, 293.66f, 311.13f, 329.63f, 440.00f, 466.16f, 587.33f},
     2.44f, .30f, 1850.f, 1.30f, 1.50f, 3.4f, 3.7f, 1.18f},
    // 3: Kraken's Lair — vaulted D minor / Dorian stone-echo arches
    {{293.66f, 329.63f, 349.23f, 392.00f, 440.00f, 523.25f, 587.33f, 659.25f},
     2.54f, .38f, 2400.f, 1.15f, 1.35f, 2.9f, 4.1f, 1.40f},
    // 4: Sunlit Reef — bright D major pentatonic sparkling caustics
    {{369.99f, 440.00f, 493.88f, 587.33f, 659.25f, 739.99f, 880.00f, 987.77f},
     2.56f, .46f, 3600.f, .84f, .82f, 2.2f, 2.5f, 1.88f},
    // 5: Kelp Forest — swaying D Dorian emerald modal warmth
    {{293.66f, 329.63f, 349.23f, 440.00f, 493.88f, 523.25f, 587.33f, 659.25f},
     2.47f, .34f, 2300.f, 1.10f, 1.18f, 3.0f, 3.2f, 1.38f},
    // 6: Whale Fall — deep solemn D Aeolian elegy
    {{220.00f, 261.63f, 293.66f, 329.63f, 349.23f, 440.00f, 466.16f, 523.25f},
     2.42f, .28f, 1700.f, 1.40f, 1.65f, 3.8f, 4.6f, 1.12f},
    // 7: Mangrove Roots — warm dappled D major 9 amber light
    {{293.66f, 329.63f, 369.99f, 440.00f, 493.88f, 554.37f, 587.33f, 659.25f},
     2.51f, .38f, 2800.f, .95f, 1.05f, 2.5f, 2.8f, 1.62f},
    // 8: Silver Tide
    {tideScaleHz, 2.58f, .48f, 3400.f, 1.1f, 1.18f, 2.9f, 3.6f, 1.52f},
    // 9: Open Voyage — weightless D suspended / Dorian pelagic glass drifting in blue water
    {{293.66f, 329.63f, 392.00f, 440.00f, 493.88f, 523.25f, 587.33f, 659.25f},
     2.44f, .28f, 2050.f, 1.48f, 1.68f, 3.6f, 4.6f, 1.18f},
    // 10: The Shipwreck — deep metallic Dorian harmonics over submerged steel
    {{220.00f, 261.63f, 293.66f, 329.63f, 392.00f, 440.00f, 493.88f, 523.25f},
     2.48f, .32f, 2000.f, 1.35f, 1.55f, 3.5f, 4.5f, 1.16f},
}};
} // namespace

float SoundscapeEngine::Voice::oscillate(size_t index, float hz, float invSr) {
    float &p = phases[index];
    p += 2 * pi * hz * invSr;
    if (p >= 2 * pi)
        p -= 2 * pi;
    return std::sin(p);
}

void SoundscapeEngine::prepareWhale(Voice &v, float intensity) {
    static_assert(std::tuple_size_v<decltype(whaleBag)> == calls.size());
    // Exhaust a shuffled set before reusing a contour, including across the seam.
    if (!whaleLeft) {
        whaleLeft = int(whaleBag.size());
        for (int i = whaleLeft - 1; i > 0; --i)
            std::swap(whaleBag[i], whaleBag[int((nextRandom() + 1) * .5f * (i + 1))]);
        if (whaleBag.back() == lastWhale)
            std::swap(whaleBag.front(), whaleBag.back());
    }
    v.style = lastWhale = whaleBag[--whaleLeft];
    const auto &call = calls[v.style];
    v.duration = call.seconds * (1.f + .17f * nextRandom());
    v.freq = call.pitch * (1.f + .14f * nextRandom()) * (v.biome == 1 ? 1.18f : 1.f);
    v.gain = (v.biome == 9 ? .084f : .148f) * intensity;
    v.paramA = .95f + .17f * nextRandom(); // pitch excursion
    v.paramB = 2.5f + 1.4f * nextRandom();
    v.paramC = nextRandom() * .29f; // lateral travel
    v.colour = 1.f + .14f * nextRandom() + .08f * drift;
    v.breath = call.air * (1.f + .3f * nextRandom());
}

float SoundscapeEngine::singWhale(Voice &v, float u, float invSr, bool controlTick) {
    const auto &call = calls[v.style];
    float t = u * 4;
    int k = std::min(3, int(t));
    float shape = mix(call.contour[k], call.contour[k + 1], ease(t - k));
    float env = ease(u / .22f) * ease((1.f - u) / .30f);
    if (v.style == 3)
        env *= ease((std::abs(u - .5f) - .035f) / .14f);
    float flutter = v.oscillate(1, v.paramB * (.78f + .42f * u), invSr);
    float bend = 1.f + .013f * flutter * env + .018f * std::sin(11.f * u + v.colour * 7.f);
    float pitch = v.freq * (1.f + v.paramA * (shape - 1.f)) * bend;
    float fundamental = v.oscillate(0, pitch, invSr);
    float throat = v.style == 4 ? .42f * v.oscillate(2, .5f * pitch, invSr) : 0.f;
    float rasp = v.style == 2 ? .16f : (v.biome == 9 ? .22f : .52f);
    float source = std::tanh(1.5f * fundamental + throat + rasp * std::sin(2 * v.phases[0]) +
                             .25f * std::sin(3 * v.phases[0])) +
                   nextRandom() * v.breath;
    // Let the mouth open a little later than the change in pitch.
    float mouth = v.colour * (.68f + .24f * shape + .21f * std::sin(pi * u * u)) * (v.biome == 9 ? .78f : 1.f);
    float lp, chest, head, hp;
    v.filterA.stepControl(source, call.firstFormant * mouth, 2.6f, sr, controlTick, lp, chest, hp);
    v.filterB.stepControl(source, call.secondFormant * (.72f + .34f * mouth), 3.2f, sr, controlTick, lp, head, hp);
    return (.32f * fundamental + .62f * chest + .32f * head) * v.gain * env;
}

float SoundscapeEngine::playRipple(const Voice &v) const {
    // Let each strike ring across the next one without taking a mixer voice per note.
    float sum = 0;
    for (int i = 0; i < v.strikeCount; ++i) {
        const auto &note = v.strikes[i];
        float t = v.age - note.start;
        if (t < 0)
            break;
        if (t >= 1.35f)
            continue;
        float angle = 2 * pi * note.frequency * t;
        float tone;
        if (v.cue == SoundCue::KelpFloats) {
            // A soft shell gives under pressure. The brief high modes die
            // away first, leaving a round, slightly detuned cavity resonance.
            float flex = 1.65f * (1.f - decayExp(54.f * t));
            tone = .82f * std::sin(angle + flex) * decayExp(14.f * t) +
                   .44f * std::sin(angle * 1.68f + flex) * decayExp(24.f * t) +
                   .28f * std::sin(angle * 3.83f) * decayExp(65.f * t);
        } else if (v.cue == SoundCue::TideChimes) {
            // Split glass modes with a brief bright glint at the attack.
            float ring = .68f * std::sin(angle) + .28f * std::sin(angle + 12.f * t);
            tone = ring * decayExp(5.f * t) + .18f * std::sin(2.71f * angle) * decayExp(15.f * t);
        } else {
            // A soft mallet excites the short upper modes of a carved bar.
            // Its hollow fundamental and the tube beneath linger together.
            float bar = std::sin(angle) * decayExp(t * (4.8f + .004f * note.frequency));
            float tube = std::sin(.998f * angle) * ease(t * 48.f) * decayExp(4.4f * t);
            float knock = .39f * std::sin(4.01f * angle) * decayExp(31.f * t) +
                          .16f * std::sin(9.83f * angle) * decayExp(78.f * t);
            tone = .74f * bar + .29f * tube + note.strength * knock;
        }
        sum += note.strength * tone * ease(t * 300.f) * ease((1.35f - t) * 8.f);
    }
    return sum * v.gain;
}

void SoundscapeEngine::prepareWindChimes(Voice &v, float intensity) {
    auto choose = [&](int &previous) {
        if (previous < 0)
            previous = int(1.5f * (1.f + nextRandom()));
        else
            previous = (previous + (nextRandom() < 0 ? 1 : 2)) % 3;
        return previous;
    };
    v.style = choose(lastWindMaterial);
    const auto &material = materials[v.style];
    v.gain = material.gain * intensity;
    v.paramC = .24f * nextRandom();
    constexpr float scale[] = {1.f, 1.125f, 1.25f, 1.5f, 1.667f, 2.f, 2.25f};
    int count = 4 + int(2.f * (1.f + nextRandom()));
    V2 normal[std::size(scale)];
    float pitch[std::size(scale)];
    for (int i = 0; i < count; ++i) {
        normal[i] = rotate({1, 0}, 2 * pi * i / count);
        pitch[i] = material.root * scale[i] * (1.f + .002f * nextRandom());
    }

    // Integrate a damped pendulum once per phrase at 120 Hz. Each tube
    // forms one side of the ring. Only normal impact speed excites it.
    int pattern = choose(lastWindPattern);
    V2 p{}, wind = rotate({1, 0}, pi * nextRandom());
    V2 velocity = wind * (10.f + 1.5f * nextRandom());
    int secondGust = 108 + int(26 * nextRandom());
    float turn = nextRandom() < 0 ? -1.f : 1.f;
    constexpr float dt = 1.f / 120.f;
    float spacing = .38f + .055f * nextRandom();
    float last = -1.f, onset = 0.f;
    for (int step = 1; step <= 540 && v.strikeCount < int(v.strikes.size()); ++step) {
        float t = step * dt;
        // One puff, a delayed crosswind, or a gust curling around the ring.
        if (pattern == 1 && step == secondGust)
            velocity += rotate(wind, turn * 1.48f) * 8.5f;
        if (pattern == 2 && t < 2.6f)
            velocity += rotate(wind, turn * 4.2f * t) * (dt * 18.f);
        velocity += (-p * 22.f - velocity * 1.04f) * dt;
        p += velocity * dt;
        for (int i = 0; i < count; ++i) {
            float penetration = dot(p, normal[i]) - 1.f;
            if (penetration <= 0)
                continue;
            p += normal[i] * -penetration;
            float speed = std::max(0.f, dot(velocity, normal[i]));
            velocity += normal[i] * (-1.68f * speed);
            if (speed > .85f && t - last > .09f) {
                // Keep the first swing intact, then bunch impacts into a
                // quick flourish without shortening the material's ring.
                onset = v.strikeCount ? onset + std::min(.31f, spacing * (t - last)) : t;
                v.strikes[v.strikeCount++] = {onset, pitch[i], clamp(.13f + .105f * speed)};
                last = t;
            }
        }
    }
    if (v.strikeCount > 4)
        v.gain *= .82f;
    v.duration = onset + 7.f / material.decay;
}

void SoundscapeEngine::prepareTideFlute(Voice &v, int style, float pace) {
    // Answer the bowls in the same E minor pentatonic register.
    const auto &scale = armonicaBiomes[v.biome].scale;
    constexpr int arcs[][3] = {{0, 2, 1}, {2, 4, 3}, {3, 1, 2}, {1, 3, 0}};
    const auto &arc = arcs[style];
    float beat = 2.3f + .6f * pace;
    v.segmentCount = 3;
    for (int i = 0; i < v.segmentCount; ++i) {
        float pitch = scale[arc[i]];
        v.segments[i] = {i * beat, (i + 1) * beat + .35f, pitch * .996f, pitch, .84f, .44f, 0.f};
    }
    v.freq = scale[arc[0]];
    v.duration = v.segments[2].tEnd + .4f;
}

void SoundscapeEngine::prepareGlassArmonica(Voice &v, float intensity, bool preview) {
    const int biomeIdx = std::clamp(v.biome, 0, int(armonicaBiomes.size()) - 1);
    const auto &spec = armonicaBiomes[size_t(biomeIdx)];
    float r0 = nextRandom() * .5f + .5f;
    float r1 = nextRandom() * .5f + .5f;
    float r2 = nextRandom() * .5f + .5f;

    // Cycle among four overlapping multi-bowl gestures without immediate repeats.
    int shape = int(r0 * 4.f) % 4;
    if (shape == lastGlassShape)
        shape = (shape + 1) % 4;
    lastGlassShape = shape;

    // Pick a comfortable starting degree that keeps the whole voicing inside the 8-note register.
    int maxRoot = shape == 3 ? 2 : 3;
    int root = int(r1 * float(maxRoot + 1)) % (maxRoot + 1);
    if (root == lastGlassPitch)
        root = (root + 1) % (maxRoot + 1);
    lastGlassPitch = root;

    // Four overlapping hand gestures across the spinning crystal spindle:
    // 0: Open constellation chord, 1: Sighing suspension, 2: Lyrical arch, 3: Deep & crystal halo answer.
    constexpr int patterns[4][4] = {
        {0, 2, 4, -1},
        {0, 3, 4, 2},
        {0, 2, 4, 3},
        {2, 0, 5, -1},
    };
    const bool somber = biomeIdx == 0 || biomeIdx == 2 || biomeIdx == 3 || biomeIdx == 6;
    const bool invertArch = shape == 2 && somber && r2 > .45f;
    const float tempoScale = (preview ? .82f : 1.f) * (1.f - .06f * drift);
    const float spacing = spec.spacing * tempoScale;

    v.style = shape;
    v.gain = .068f * intensity;
    v.paramA = spec.spindleHz * (.92f + .16f * r2); // Shared spindle rotation speed (Hz)
    v.paramB = spec.modeRatio + .03f * nextRandom();
    v.paramC = (nextRandom() < 0.f ? -1.f : 1.f) * (biomeIdx == 4 ? .52f : .38f); // Stereo sweep across spindle
    v.colour = spec.sheen * (.92f + .16f * r0 + .06f * drift);
    v.breath = spec.bloom * (preview ? .90f : 1.f); // Wet-finger attack time

    float at = 0.f;
    float maxEnd = 0.f;
    v.strikeCount = 0;
    for (int i = 0; i < 4; ++i) {
        int off = patterns[shape][i];
        if (off < 0)
            break;
        if (invertArch) {
            constexpr int desc[4] = {4, 2, 3, 0};
            off = desc[i];
        }
        int deg = std::clamp(root + off, 0, 7);
        float hz = spec.scale[size_t(deg)] * (1.f + .0008f * nextRandom());
        float holdMul = (i == 0 && (shape == 0 || shape == 1)) ? 1.32f
                        : (i == 1 && shape == 1)                ? .78f
                                                                : (.92f + .16f * (nextRandom() * .5f + .5f));
        float hold = spec.hold * tempoScale * holdMul;
        float rel = spec.ring * tempoScale * (.90f + .20f * (nextRandom() * .5f + .5f));
        float str = i == 0 ? 1.f : (i == 1 ? .84f : (i == 2 ? .76f : .68f));
        v.strikes[size_t(v.strikeCount++)] = {at, hz, str, hold, rel};
        maxEnd = std::max(maxEnd, at + hold + rel);
        float gapMul = (shape == 1 && i == 2) ? .72f : (.86f + .28f * (nextRandom() * .5f + .5f));
        at += spacing * gapMul;
    }
    v.freq = v.strikes[0].frequency;
    v.duration = maxEnd + .25f;
}

float SoundscapeEngine::playGlassArmonica(Voice &v, float invSr, bool controlTick) {
    const int biomeIdx = std::clamp(v.biome, 0, int(armonicaBiomes.size()) - 1);
    const auto &spec = armonicaBiomes[size_t(biomeIdx)];
    const float spindleAngle = 2.f * pi * v.paramA * v.age;
    // Shared spindle turn gently modulates finger pressure and glass shimmer across all active bowls.
    const float turn = .88f + .085f * std::sin(spindleAngle) + .035f * std::sin(2.f * spindleAngle);

    float toneSum = 0.f;
    float rubWeight = 0.f;
    float rubFreqSum = 0.f;
    const int bowlCount = std::min(v.strikeCount, 4);
    for (int i = 0; i < bowlCount; ++i) {
        const auto &b = v.strikes[size_t(i)];
        float t = v.age - b.start;
        if (t < 0.f)
            break;
        if (t >= b.hold + b.release)
            continue;

        float attackTime = std::max(.25f, v.breath * (.92f + .08f * float(i)));
        float wake = ease(t / attackTime);
        float bloom = wake * wake;
        float contact = 0.f;
        float ringEnv = 0.f;
        if (t <= b.hold) {
            contact = bloom * ease((b.hold - t) / .38f);
            ringEnv = bloom;
        } else {
            float tRel = t - b.hold;
            ringEnv = decayExp(tRel * (3.8f / std::max(.4f, b.release))) * ease((b.release - tRel) / .45f);
        }

        // Subtle spindle-coupled micro-shimmer as the wet fingertip circles each spun rim.
        float rimShimmer = std::sin(spindleAngle + float(i) * 1.618f);
        float f = b.frequency * (1.f + .0016f * rimShimmer * (.35f + .65f * contact) - .0011f * contact);

        // Fundamental (2,0) doublet: blown crystal asymmetry produces a gentle natural shimmer.
        float s0 = v.oscillate(size_t(i), f, invSr);
        float p0 = v.phases[size_t(i)];
        float splitAngle = (.48f + .17f * float(i)) * 2.f * pi * t;
        float doublet = .78f * s0 + .22f * std::sin(p0 + splitAngle);

        // Nonlinear wet-skin stick-slip 2nd harmonic warmth (stronger while finger is on the glass).
        float stickSlip = .11f * (.22f + .78f * contact) * std::sin(2.f * p0);

        // Inharmonic (3,0) glass mode wrapped independently on phases[4..7] (zero wrap clicks),
        // plus (4,0) crystal halo at (2*modeRatio - 1)*f via continuous phase combination 2*p1 - p0.
        float mode3 = v.oscillate(size_t(4 + i), f * v.paramB, invSr);
        float p1 = v.phases[size_t(4 + i)];
        float mode3Env = ringEnv * ringEnv;
        float halo = std::sin(2.f * p1 - p0) * (.30f * contact * ringEnv + .70f * mode3Env * ringEnv);

        float bowlSig = doublet * ringEnv + stickSlip * ringEnv +
                        v.colour * (.28f * mode3 * mode3Env + .095f * halo);
        toneSum += bowlSig * b.strength * (.90f + .10f * turn);

        // Satin wet-finger friction wakes the rim early, then settles softly under the pure crystal tone.
        float rub = 0.f;
        if (t <= b.hold) {
            float lift = ease((b.hold - t) / .28f);
            float catchRub = ease(t / .35f) * (1.f - .65f * wake) * lift;
            rub = (.55f * catchRub + .24f * contact * turn) * b.strength;
        }
        rubWeight += rub;
        rubFreqSum += rub * f;
    }

    float rubFreq = rubWeight > 1e-4f ? (rubFreqSum / rubWeight) : v.freq;
    float raw = nextRandom();
    float lp, bpFund, bpHigh, hp;
    v.filterA.stepControl(raw, rubFreq, 11.f, sr, controlTick, lp, bpFund, hp);
    v.filterB.stepControl(raw, std::min(rubFreq * v.paramB, sr * .38f), 6.5f, sr, controlTick, lp, bpHigh, hp);
    float friction = std::min(1.5f, rubWeight) * (.15f * bpFund + .085f * v.colour * bpHigh);

    v.filterC.step(toneSum + friction, spec.bodyCut, .72f, sr, lp, bpFund, hp);
    return lp * v.gain;
}

void SoundscapeEngine::prepareContrabassFlute(Voice &v, float intensity, bool preview) {
    // Ethereal overblown contrabass harmonic wind-flute: a feather-light whisper of air across
    // a long low-D wooden bore wakes translucent upper harmonics (A3..A4) wrapped in pitched
    // hollow wind resonance, with only a ghost-faint sympathetic D3 pedal halo far underneath.
    float r0 = nextRandom() * .5f + .5f;
    float r1 = nextRandom() * .5f + .5f;
    float r2 = nextRandom() * .5f + .5f;

    int style = int(r0 * 5.f) % 5;
    if (style == lastDroneFluteStyle)
        style = (style + 1) % 5;
    lastDroneFluteStyle = style;

    const bool deepBore = v.biome == 2 || v.biome == 6;
    const float droneHz = deepBore ? 110.00f : 146.83f;
    const float tempo = (preview ? .78f : (1.06f + .18f * r1)) * (1.f - .05f * drift);

    // Suspended harmonic ratios above the D3 open bore (A3, C4, D4, E4, G4, A4):
    // open fourths, fifths and ninths that glide weightlessly and blend into every adjacent biome.
    static constexpr std::array<float, 6> ratios = {1.500f, 1.782f, 2.000f, 2.245f, 2.670f, 3.000f};

    struct StepSpec {
        int deg;
        float beats, pressure, grace, breathGap;
    };
    static constexpr StepSpec phrase0[] = {
        // Endless Glide: three long, weightless harmonic breaths drifting across a fourth and ninth
        {0, 3.20f, .82f, 0.f, 0.f},
        {2, 4.10f, .96f, 0.f, 0.f},
        {3, 3.60f, .84f, 0.f, 0.f},
    };
    static constexpr StepSpec phrase1[] = {
        // Two Whispers on the Current: soft ninth lift -> long horizon stillness -> high glide home
        {2, 2.05f, .86f, 0.f, 0.f},
        {3, 1.80f, .92f, 0.f, 2.45f},
        {4, 2.20f, .95f, 0.f, 0.f},
        {2, 3.40f, .86f, 0.f, 0.f},
    };
    static constexpr StepSpec phrase2[] = {
        // Sunlit Thermal: octave harmonic opening silently to the twelfth and settling on the ninth
        {2, 3.30f, .84f, 0.f, 0.f},
        {5, 3.80f, .98f, 0.f, 0.f},
        {3, 3.60f, .86f, 0.f, 0.f},
    };
    static constexpr StepSpec phrase3[] = {
        // Receding Horizon: single floating ninth -> open-ocean ma pause -> gentle descent to the fifth
        {3, 3.45f, .92f, 0.f, 2.45f},
        {2, 2.35f, .88f, 0.f, 0.f},
        {0, 3.80f, .82f, 0.f, 0.f},
    };
    static constexpr StepSpec phrase4[] = {
        // Pelagic Drift: quiet modal sigh -> stillness while echo hangs -> serene octave harmonic
        {0, 2.05f, .84f, 0.f, 0.f},
        {1, 1.75f, .90f, 0.f, 2.40f},
        {2, 4.10f, .94f, 0.f, 0.f},
    };

    const StepSpec *seq = phrase0;
    int len = int(std::size(phrase0));
    switch (style) {
    case 1:
        seq = phrase1;
        len = int(std::size(phrase1));
        break;
    case 2:
        seq = phrase2;
        len = int(std::size(phrase2));
        break;
    case 3:
        seq = phrase3;
        len = int(std::size(phrase3));
        break;
    case 4:
        seq = phrase4;
        len = int(std::size(phrase4));
        break;
    default:
        break;
    }

    v.style = style;
    v.freq = droneHz * (1.f + .0025f * nextRandom());
    v.gain = (preview ? .158f : .102f) * intensity;
    v.paramA = 3.40f + .42f * r2;                          // Slow, delicate shimmer rate (Hz)
    v.paramB = deepBore ? .15f : .11f;                     // Veiled sympathetic open-bore D3 ghost
    v.paramC = (nextRandom() < 0.f ? -1.f : 1.f) * .36f;   // Wide, lazy horizon stereo drift
    v.colour = .86f + .18f * r1 + .06f * drift;            // Warm flute air-column veil
    v.breath = .92f + .20f * r2;                           // Delicate wind-whisper halo

    float at = 0.f;
    v.strikeCount = 0;
    for (int i = 0; i < len && v.strikeCount < int(v.strikes.size()); ++i) {
        float hold = seq[i].beats * tempo * (.96f + .08f * (nextRandom() * .5f + .5f));
        float targetHz = v.freq * ratios[size_t(seq[i].deg)];
        v.strikes[size_t(v.strikeCount++)] = {at, targetHz, seq[i].pressure, hold, seq[i].grace};
        at += hold + seq[i].breathGap * tempo;
    }
    v.lastPitch = v.strikes[0].frequency;
    v.duration = at + .85f;
}

float SoundscapeEngine::playContrabassFlute(Voice &v, float invSr, bool controlTick) {
    // Evaluate slow breath envelope, gliding harmonic target, and floating mid-phrase spaces (ma).
    float breathEnv = 0.f;
    float toneArtic = 1.f;
    float targetPitch = v.lastPitch;
    float targetPressure = .80f;
    float noteAge = 0.f;

    for (int i = 0; i < v.strikeCount; ++i) {
        const auto &s = v.strikes[size_t(i)];
        const bool breathStart = (i == 0) || (s.start - (v.strikes[size_t(i - 1)].start + v.strikes[size_t(i - 1)].hold) > .15f);
        const bool breathEnd = (i + 1 == v.strikeCount) ||
                               (v.strikes[size_t(i + 1)].start - (s.start + s.hold) > .15f);
        const float tailAllow = breathEnd ? .48f : 0.f;
        if (v.age < s.start || v.age > s.start + s.hold + tailAllow)
            continue;

        float localT = v.age - s.start;
        float att = breathStart ? ease(localT / .92f) : 1.f;
        float rel = breathEnd ? ease(((s.hold + tailAllow) - localT) / .98f) : 1.f;
        float env = att * rel;
        if (env >= breathEnv) {
            breathEnv = env;
            noteAge = localT;
            targetPressure = s.strength;
            targetPitch = s.frequency;
            if (!breathStart && localT < .28f &&
                std::abs(s.frequency - v.strikes[size_t(i - 1)].frequency) > .5f) {
                // Melting between harmonics briefly veils the core into pure pitched wind.
                toneArtic = 1.f - .22f * std::sin(pi * clamp(localT / .28f, 0.f, 1.f));
            }
        }
    }

    // Silky ~135 ms harmonic glide so notes float weightlessly like thermal currents.
    v.lastPitch += (targetPitch - v.lastPitch) * (1.f - std::exp(-invSr / .135f));

    float vibWake = ease((noteAge - .65f) / .85f) * breathEnv;
    float vib = v.oscillate(3, v.paramA, invSr) * vibWake;
    float airDrift = v.oscillate(4, .23f, invSr);
    float pressure = clamp(breathEnv * (targetPressure * (.91f + .09f * airDrift) + .045f * vib), 0.f, 1.1f);

    float fDrone = v.freq * (1.f + .0012f * airDrift);
    float fMel = std::max(110.f, v.lastPitch * (1.f + .0024f * airDrift + .0032f * vib));

    // Softly tuned wooden air-column cavities give a feather-light, hiss-free whisper on the wind.
    float rawAir = nextRandom();
    float lp1, bpCav1, hp1, lp2, bpCav2, hp2;
    float cav1Cut = std::clamp(fMel, 110.f, sr * .34f);
    float cav2Cut = std::clamp(fMel * 1.998f, 220.f, sr * .34f);
    v.filterA.stepControl(rawAir, cav1Cut, 8.0f, sr, controlTick, lp1, bpCav1, hp1);
    v.filterB.stepControl(rawAir, cav2Cut, 3.8f, sr, controlTick, lp2, bpCav2, hp2);

    // Dark, heavily damped wide-bore waveguide adds organic air-column breath life without reedy edge.
    float boreDelayF = std::clamp(sr / fMel - 1.5f, 16.f, float(v.bore.size() - 4));
    size_t bdInt = size_t(boreDelayF);
    float bdFrac = boreDelayF - float(bdInt);
    size_t br0 = (v.boreIdx + v.bore.size() - bdInt) % v.bore.size();
    size_t br1 = (br0 + v.bore.size() - 1) % v.bore.size();
    float boreOut = v.bore[br0] * (1.f - bdFrac) + v.bore[br1] * bdFrac;
    v.boreLp = flushDenormal(v.boreLp + (boreOut - v.boreLp) * .22f);
    float refl = flushDenormal(v.boreLp - v.dcX + .994f * v.dcY);
    v.dcX = v.boreLp;
    v.dcY = refl;

    float drive = ease(breathEnv / .14f);
    float jetPress = drive * (.84f + .04f * pressure + .038f * bpCav2);
    float jetIn = jetPress - .48f * refl;
    float jetDelayF = std::clamp(boreDelayF * .48f, 4.f, float(v.jet.size() - 4));
    size_t jdInt = size_t(jetDelayF);
    float jdFrac = jetDelayF - float(jdInt);
    size_t jr0 = (v.jetIdx + v.jet.size() - jdInt) % v.jet.size();
    size_t jr1 = (jr0 + v.jet.size() - 1) % v.jet.size();
    float jetDelayed = v.jet[jr0] * (1.f - jdFrac) + v.jet[jr1] * jdFrac;
    v.jet[v.jetIdx] = jetIn;
    v.jetIdx = (v.jetIdx + 1) % v.jet.size();
    float jx = clamp(jetDelayed, -1.f, 1.f);
    float jetNonlin = clamp(jx * (jx * jx - 1.f), -1.f, 1.f);
    v.bore[v.boreIdx] = flushDenormal(clamp(drive * (.86f * jetNonlin + .50f * refl), -1.2f, 1.2f));
    v.boreIdx = (v.boreIdx + 1) % v.bore.size();

    // Pitched wind arrives first; gossamer harmonic flute blooms inside the wind and dissolves back into air.
    float toneGate = ease((breathEnv - .14f) / .84f);
    float dFund = v.oscillate(0, fDrone, invSr);
    float mFund = v.oscillate(2, fMel, invSr);
    float pM = v.phases[2];
    float melPure = mFund * .76f + .10f * std::sin(2.f * pM);

    float windHalo = (bpCav1 * .28f + bpCav2 * .13f) * breathEnv * (.24f + .56f * (1.f - toneGate)) * v.breath;
    float fluteCore = ((.18f * refl + .76f * melPure) * toneArtic + v.paramB * dFund * toneGate) *
                      toneGate * (.76f + .24f * pressure);

    float bodyCut = std::min((880.f + 260.f * pressure) * v.colour, sr * .36f);
    float lpOut, bpOut, hpOut;
    v.filterC.stepControl(fluteCore + windHalo, bodyCut, .70f, sr, controlTick, lpOut, bpOut, hpOut);
    return lpOut * v.gain * ease((v.duration - v.age) / .65f);
}

void SoundscapeEngine::prepareHandpan(Voice &v, float intensity, bool preview) {
    // Suspended D-quartal / Dorian harmonic shells: 3 to 4 unhurried, softly brushed tones
    // drifting into open water at the pace of a sea turtle's glide.
    static constexpr std::array<float, 7> notes = {
        146.83f, 220.00f, 261.63f, 293.66f, 329.63f, 392.00f, 440.00f};
    float r0 = nextRandom() * .5f + .5f;
    float r1 = nextRandom() * .5f + .5f;
    int shape = int(r0 * 4.f) % 4;
    if (shape == lastHandpanShape)
        shape = (shape + 1) % 4;
    lastHandpanShape = shape;

    static constexpr int patterns[4][4] = {
        {0, 1, 3, 4},
        {1, 3, 5, 3},
        {0, 2, 3, 1},
        {1, 4, 6, 3},
    };
    const int count = preview ? 4 : (3 + int(r1 * 2.f) % 2);
    const float pulse = (preview ? .82f : (1.18f + .28f * r1)) * (1.f - .04f * drift);

    v.style = shape;
    v.gain = (preview ? .108f : .084f) * intensity;
    v.paramC = (nextRandom() < 0.f ? -1.f : 1.f) * .36f;
    v.strikeCount = 0;
    float at = 0.f;
    for (int i = 0; i < count; ++i) {
        int deg = patterns[shape][i];
        float hz = notes[size_t(deg)] * (1.f + .0010f * nextRandom());
        float accent = i == 0 ? .94f : (i + 1 == count ? .78f : .84f);
        v.strikes[size_t(v.strikeCount++)] = {at, hz, accent * (.92f + .16f * (nextRandom() * .5f + .5f))};
        float stretch = 1.f + .20f * float(i);
        at += pulse * stretch * (.94f + .12f * (nextRandom() * .5f + .5f));
    }
    v.freq = v.strikes[0].frequency;
    v.duration = v.strikes[size_t(v.strikeCount - 1)].start + 5.3f;
}

float SoundscapeEngine::playHandpan(Voice &v, float invSr) {
    (void)invSr;
    float sum = 0.f;
    for (int i = 0; i < v.strikeCount; ++i) {
        const auto &hit = v.strikes[size_t(i)];
        float t = v.age - hit.start;
        if (t < 0.f)
            break;
        if (t >= 5.2f)
            continue;

        // Brushed flesh-pad bloom (~36 ms) removes percussive slap while keeping warm shell resonance.
        float attack = ease(t * 28.f);
        float flex = .14f * hit.strength * (1.f - decayExp(28.f * t));
        float phase = 2.f * pi * hit.frequency * t;

        float dRate = .88f + .0012f * hit.frequency;
        float m1 = (.78f * std::sin(phase + flex) + .22f * std::sin(phase + flex + 2.8f * t)) * decayExp(t * dRate);
        float m2 = .26f * std::sin(2.f * phase + 1.2f * flex) * decayExp(t * dRate * 1.75f);
        float m3 = .12f * hit.strength * std::sin(2.998f * phase) * decayExp(t * dRate * 2.6f);
        float gu = .055f * hit.strength * std::sin(2.f * pi * 96.f * t) * decayExp(12.f * t);

        sum += hit.strength * attack * ease((5.2f - t) * 1.6f) * (m1 + m2 + m3 + gu);
    }
    float lp, bp, hp;
    v.filterA.step(sum, std::min(1450.f, sr * .38f), .68f, sr, lp, bp, hp);
    return lp * v.gain;
}

void SoundscapeEngine::prepareSilkHarmonics(Voice &v, float intensity) {
    // Two or three translucent string flageolets in open D fifths and ninths,
    // drifting sparsely like shafts of sunlight descending through blue water.
    static constexpr std::array<float, 6> flageolets = {
        293.66f, 329.63f, 392.00f, 440.00f, 587.33f, 659.25f};
    float r0 = nextRandom() * .5f + .5f;
    float r1 = nextRandom() * .5f + .5f;
    int root = int(r0 * 4.f) % 4;
    if (root == lastSilkRoot)
        root = (root + 1) % 4;
    lastSilkRoot = root;
    int count = 2 + int(r1 * 2.f) % 2; // 2..3 sparse glints
    bool rising = nextRandom() >= 0.f;

    v.gain = .066f * intensity;
    v.paramC = (nextRandom() < 0.f ? -1.f : 1.f) * .44f;
    v.strikeCount = 0;
    float at = .03f;
    for (int i = 0; i < count; ++i) {
        int step = rising ? i : (count - 1 - i);
        int idx = std::clamp(root + step, 0, int(flageolets.size()) - 1);
        float hz = flageolets[size_t(idx)] * (1.f + .0009f * nextRandom());
        float str = (.92f - .14f * float(i)) * (.90f + .16f * (nextRandom() * .5f + .5f));
        v.strikes[size_t(v.strikeCount++)] = {at, hz, str};
        at += (1.18f + .55f * (nextRandom() * .5f + .5f)) * (1.f + .18f * float(i));
    }
    v.freq = v.strikes[0].frequency;
    v.duration = v.strikes[size_t(v.strikeCount - 1)].start + 4.0f;
}

float SoundscapeEngine::playSilkHarmonics(Voice &v, float invSr) {
    (void)invSr;
    float sum = 0.f;
    for (int i = 0; i < v.strikeCount; ++i) {
        const auto &hit = v.strikes[size_t(i)];
        float t = v.age - hit.start;
        if (t < 0.f)
            break;
        if (t >= 3.95f)
            continue;

        // Soft 35 ms harmonic bloom without pluck-noise snap.
        float attack = ease(t * 29.f);
        float settle = .18f * (1.f - decayExp(16.f * t));
        float phase = 2.f * pi * hit.frequency * t;
        float pure = (.80f * std::sin(phase + settle) + .20f * std::sin(phase * 1.0010f + settle)) *
                     decayExp(t * (1.08f + .0005f * hit.frequency));
        float overtone = .10f * hit.strength * std::sin(2.001f * phase) * decayExp(t * 3.8f);
        float openGhost = .065f * std::sin(.5f * phase) * decayExp(t * 6.4f);
        sum += hit.strength * attack * ease((3.95f - t) * 1.8f) * (pure + overtone + openGhost);
    }
    float lp, bp, hp;
    v.filterA.step(sum, std::min(1700.f, sr * .38f), .68f, sr, lp, bp, hp);
    return lp * v.gain;
}

float SoundscapeEngine::playInstrument(Voice &v, float u, float invSr, bool controlTick) {
    float env = ease(u / .31f) * ease((1 - u) / .4f);
    float lp, bp, hp;
    switch (v.cue) {
    case SoundCue::WindChimes: {
        const auto &m = materials[v.style];
        float source = 0;
        for (int i = 0; i < v.strikeCount; ++i) {
            const auto &hit = v.strikes[i];
            float t = v.age - hit.start;
            if (t < 0)
                break;
            float phase = 2.f * pi * hit.frequency * t;
            float body = std::sin(phase);
            if (m.split > 0)
                body = mix(body, std::sin(phase * (1.f + m.split)), .32f);
            float ring = decayExp(m.decay * t);
            float partial = m.brightness * hit.strength * std::sin(m.overtone * phase);
            source += hit.strength * ease(155.f * t) * ring * (body + ring * ring * partial);
        }
        v.filterA.step(source, 875.f, .68f, sr, lp, bp, hp);
        return lp * v.gain;
    }
    case SoundCue::CanopyRain:
    case SoundCue::CanopyWind: {
        float gust = .5f + .5f * std::sin(1.47f * v.age + v.paramA + .84f * std::sin(v.age * 2.13f));
        float source = nextRandom();
        bool rain = v.cue == SoundCue::CanopyRain;
        if (rain) {
            // Widely spaced impulses excite the surface under a wash of finer rain.
            v.clickTimer -= invSr;
            if (v.clickTimer <= 0.f) {
                source += 7.f * nextRandom();
                v.clickTimer = (.015f + .014f * nextRandom()) / (.7f + gust);
            }
        }
        v.filterA.stepControl(source, v.freq * (.8f + .38f * gust), rain ? 2.4f : 1.12f, sr, controlTick, lp, bp, hp);
        float wind = lp;
        v.filterB.step(bp, rain ? 570.f : 280.f, .76f, sr, lp, bp, hp);
        return (lp + (rain ? 0.f : .57f * wind)) * v.gain * env * (.45f + .55f * gust);
    }
    case SoundCue::DistantBirds:
    case SoundCue::LeafDrops: {
        bool birds = v.cue == SoundCue::DistantBirds;
        float source = 0;
        for (int i = 0; i < v.strikeCount; ++i) {
            const auto &note = v.strikes[i];
            float t = v.age - note.start;
            if (t < 0 || t > .41f)
                continue;
            float phase = 2.f * pi * t * note.frequency;
            if (birds) {
                float x = t / (.22f + .05f * (i % 2));
                float arc = .81f + x * (.57f - .39f * x);
                source += note.strength * ease(x * 6) * ease((1.f - x) * 2.2f) *
                          std::sin(phase * arc + .9f * std::sin(64.f * t));
            } else {
                float drop = std::sin(phase * (1.f + .74f * t)) * decayExp(24.f * t);
                source += note.strength * ease(t * 270.f) * drop;
            }
        }
        v.filterA.step(source, birds ? 445.f : 365.f, .67f, sr, lp, bp, hp);
        return lp * v.gain;
    }
    case SoundCue::FrondBrush: {
        // The blades slide together in two passes. Short catches on the
        // rough edges excite a pair of muted, shifting resonances.
        float turn = std::sin(2 * pi * u);
        float contact = turn * turn * (turn > 0 ? 1.f : .67f);
        float grain = .5f + .5f * std::sin(v.paramA * v.age + v.paramB + 2.f * std::sin(4.3f * v.age));
        float rub = contact * (.55f + .45f * grain * grain);
        float f = v.freq * (.8f + .33f * contact + .05f * std::sin(2.4f * v.age));
        v.filterA.stepControl(nextRandom(), f, 3.6f, sr, controlTick, lp, bp, hp);
        float body = bp;
        v.filterB.stepControl(hp, f * (2.34f + .21f * turn), 2.8f, sr, controlTick, lp, bp, hp);
        float fibre = v.oscillate(0, f * .76f, invSr) * .058f;
        return (body + .43f * bp + fibre) * rub * v.gain * (.78f + .22f * smoothCurrent);
    }
    case SoundCue::Trautonium: {
        // A sliding oscillator and two frequency dividers. Soft saturation
        // supplies the reed edge as the resonant filter opens.
        float glide = std::sin(pi * u) * v.paramA + .009f * std::sin(13 * u);
        float f = v.freq * (1 + glide);
        float reed = v.oscillate(0, f, invSr);
        reed += .32f * std::sin(2 * v.phases[0]);
        float divided =
            .84f * v.oscillate(1, f / 2, invSr) + .55f * v.oscillate(2, f / (v.style ? 3 : 4), invSr);
        float pressure = .48f + .23f * std::sin(8 * u + v.paramB) + .15f * drift;
        float raw = std::tanh(divided + reed * pressure);
        v.filterA.stepControl(raw, f * (.68f + 1.48f * pressure), 1.45f, sr, controlTick, lp, bp, hp);
        return (lp * .8f + bp * .24f) * env * v.gain;
    }
    case SoundCue::BoneResonance: {
        // Pressure builds, slips, then releases. A second, less resonant
        // piece answers as the higher modes of the first one die away.
        float load = ease(u / .17f);
        float slip = ease((u - .17f) / .061f);
        float flex = load - slip;
        float f = v.freq * (1.f + .075f * flex - .047f * slip);
        float body = v.oscillate(0, f, invSr);
        float hollow = v.oscillate(1, f * v.paramA, invSr);
        float ring = v.oscillate(2, f * v.colour, invSr);
        float grain = .5f + .5f * v.oscillate(3, 3.5f + 6.f * flex, invSr);
        v.filterA.stepControl(nextRandom(), f * (4.f + 2.f * grain), 4.5f, sr, controlTick, lp, bp, hp);
        float rub = flex * (.13f + .87f * grain * grain) * bp;
        float decay = decayExp(5.3f * std::max(0.f, u - .18f));
        float first = load * decay * (.58f * body + .39f * hollow + .21f * decay * ring);
        float delay = std::max(0.f, u - v.paramB);
        float answer = ease(delay / .09f) * decayExp(6.2f * delay);
        float reply = v.oscillate(4, v.freq * .79f, invSr) + .64f * v.oscillate(5, v.freq * 1.48f, invSr);
        return (first + .69f * rub + .33f * answer * reply) * ease((1.f - u) / .24f) * v.gain;
    }
    case SoundCue::TrumpetMarine: {
        // A single bowed string. A lightly touching finger brings out one
        // natural harmonic then the adjacent one. The loose bridge rattles
        // on just one side of the vibration at the crest of the bow stroke.
        float f = v.freq * (1 + .0028f * std::sin(v.age * 4.3f) + .006f * std::sin(6 * u));
        float touch = ease((u - .26f) / .53f);
        float body = v.oscillate(0, f, invSr);
        float bow = mix(v.oscillate(1, f * v.paramA, invSr), v.oscillate(2, f * v.paramB, invSr), touch);
        float contact = std::max(0.f, bow * env - .56f - .13f * std::sin(v.age * 2.4f));
        float friction = nextRandom() * (.035f + contact * .32f);
        v.filterA.stepControl(contact + friction, f * (9.f + 3.f * v.colour), 2.4f, sr, controlTick, lp, bp, hp);
        return (body * .24f + bow * .57f + .58f * bp) * env * v.gain;
    }
    case SoundCue::IceFracture: {
        float tension = decayExp(v.age * 2.3f);
        float ping = v.oscillate(0, v.freq * (.32f + .68f * tension), invSr);
        float creak = v.oscillate(1, v.freq * (.16f + .045f * std::sin(9 * u)), invSr);
        v.filterA.step(nextRandom(), v.freq * (1 + tension), 4.f, sr, lp, bp, hp);
        return (ping * tension + .44f * bp * tension + .5f * creak * env) * ease(v.age * 68.f) *
               ease((1 - u) * 5) * v.gain;
    }
    default: {
        // Irregular clusters, with a separate pressure envelope for each grain.
        bool snap = v.cue == SoundCue::ReefCrackle;
        bool gas = v.cue == SoundCue::VentBubbles;
        v.clickTimer -= invSr;
        if (v.clicksLeft && v.clickTimer <= 0) {
            --v.clicksLeft;
            v.clickTimer = v.clickInterval * (1.f + .56f * nextRandom());
            v.paramA = v.freq * (1.f + .31f * nextRandom());
            v.paramB = .72f + .27f * nextRandom();
            v.paramC = 0;
        }
        v.paramC += invSr;
        float decay = decayExp(v.paramC * (snap ? 126.f : gas ? 32.f : 13.f));
        float pressure = ease(v.paramC * (snap ? 950.f : 240.f)) * decay;
        float f = v.paramA * (1.f + (gas ? .65f : .27f) * (1.f - decay));
        float ring = v.oscillate(0, f, invSr);
        v.filterA.step(nextRandom(), f * 1.12f, 2.3f, sr, lp, bp, hp);
        float grain = snap ? bp * .88f + .22f * ring : .74f * ring + (gas ? .32f : .14f) * bp;
        return grain * v.paramB * pressure * v.gain * ease((1.f - u) * 6);
    }
    }
}
} // namespace tank
