#include "audio.hpp"

namespace tank {
namespace {
float ease(float x) {
    x = clamp(x);
    return x * x * (3.f - 2.f * x);
}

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
    v.gain = .148f * intensity;
    v.paramA = .95f + .17f * nextRandom(); // pitch excursion
    v.paramB = 2.5f + 1.4f * nextRandom();
    v.paramC = nextRandom() * .29f; // lateral travel
    v.colour = 1.f + .14f * nextRandom() + .08f * drift;
    v.breath = call.air * (1.f + .3f * nextRandom());
}

float SoundscapeEngine::singWhale(Voice &v, float u, float invSr) {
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
    float rasp = v.style == 2 ? .16f : .52f;
    float source = std::tanh(1.5f * fundamental + throat + rasp * std::sin(2 * v.phases[0]) +
                             .25f * std::sin(3 * v.phases[0])) +
                   nextRandom() * v.breath;
    // Let the mouth open a little later than the change in pitch.
    float mouth = v.colour * (.68f + .24f * shape + .21f * std::sin(pi * u * u));
    float lp, chest, head, hp;
    v.filterA.step(source, call.firstFormant * mouth, 2.6f, sr, lp, chest, hp);
    v.filterB.step(source, call.secondFormant * (.72f + .34f * mouth), 3.2f, sr, lp, head, hp);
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
            float flex = 1.65f * (1.f - std::exp(-54.f * t));
            tone = .82f * std::sin(angle + flex) * std::exp(-14.f * t) +
                   .44f * std::sin(angle * 1.68f + flex) * std::exp(-24.f * t) +
                   .28f * std::sin(angle * 3.83f) * std::exp(-65.f * t);
        } else if (v.cue == SoundCue::TideChimes) {
            // Split glass modes with a brief bright glint at the attack.
            float ring = .68f * std::sin(angle) + .28f * std::sin(angle + 12.f * t);
            tone = ring * std::exp(-5.f * t) + .18f * std::sin(2.71f * angle) * std::exp(-15.f * t);
        } else {
            // A soft mallet excites the short upper modes of a carved bar.
            // Its hollow fundamental and the tube beneath linger together.
            float bar = std::sin(angle) * std::exp(-t * (4.8f + .004f * note.frequency));
            float tube = std::sin(.998f * angle) * ease(t * 48.f) * std::exp(-4.4f * t);
            float knock = .39f * std::sin(4.01f * angle) * std::exp(-31.f * t) +
                          .16f * std::sin(9.83f * angle) * std::exp(-78.f * t);
            tone = .74f * bar + .29f * tube + note.strength * knock;
        }
        sum += note.strength * tone * ease(t * 300.f) * ease((1.35f - t) * 8.f);
    }
    return sum * v.gain;
}

float SoundscapeEngine::playInstrument(Voice &v, float u, float invSr) {
    float env = ease(u / .31f) * ease((1 - u) / .4f);
    float lp, bp, hp;
    switch (v.cue) {
    case SoundCue::FrondBrush: {
        // The blades slide together in two passes. Short catches on the
        // rough edges excite a pair of muted, shifting resonances.
        float turn = std::sin(2 * pi * u);
        float contact = turn * turn * (turn > 0 ? 1.f : .67f);
        float grain = .5f + .5f * std::sin(v.paramA * v.age + v.paramB + 2.f * std::sin(4.3f * v.age));
        float rub = contact * (.55f + .45f * grain * grain);
        float f = v.freq * (.8f + .33f * contact + .05f * std::sin(2.4f * v.age));
        v.filterA.step(nextRandom(), f, 3.6f, sr, lp, bp, hp);
        float body = bp;
        v.filterB.step(hp, f * (2.34f + .21f * turn), 2.8f, sr, lp, bp, hp);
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
        v.filterA.step(raw, f * (.68f + 1.48f * pressure), 1.45f, sr, lp, bp, hp);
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
        v.filterA.step(nextRandom(), f * (4.f + 2.f * grain), 4.5f, sr, lp, bp, hp);
        float rub = flex * (.13f + .87f * grain * grain) * bp;
        float decay = std::exp(-5.3f * std::max(0.f, u - .18f));
        float first = load * decay * (.58f * body + .39f * hollow + .21f * decay * ring);
        float delay = std::max(0.f, u - v.paramB);
        float answer = ease(delay / .09f) * std::exp(-6.2f * delay);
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
        v.filterA.step(contact + friction, f * (9.f + 3.f * v.colour), 2.4f, sr, lp, bp, hp);
        return (body * .24f + bow * .57f + .58f * bp) * env * v.gain;
    }
    case SoundCue::GlassChoir: {
        // A wet fingertip catches the rim once per turn. The vibration builds
        // after contact, then rings freely once the finger lifts.
        float angle = 2 * pi * v.paramA * v.age + v.paramB + .32f * std::sin(14.f * u);
        float touch = ease(v.age / .65f) * ease((v.duration - v.age - 1.45f) / .78f);
        float pressure = touch * (.78f + .16f * std::sin(angle) + .06f * std::sin(2 * angle));
        float drive = ease((pressure - .28f) / .65f);
        v.breath += (drive - v.breath) * invSr * (drive > v.breath ? 2.8f : 1.95f);

        // A small lagging wave in the water bends both modes of the rim.
        float wave = std::sin(angle - 1.4f) + .34f * std::sin(2 * angle - .6f);
        float f = v.freq * (1.f + .0048f * v.colour * v.breath * wave - .0025f * pressure);
        float rim = .84f * v.oscillate(0, f, invSr) + .16f * v.oscillate(1, f + v.paramC, invSr);
        float overtone = v.oscillate(2, 2.71f * f, invSr);
        v.filterA.step(nextRandom(), f * 2.71f, 5.f, sr, lp, bp, hp);
        float friction = pressure * (.075f * overtone * v.breath + (.45f - .33f * v.breath) * bp);
        return (rim * v.breath + friction) * ease((v.duration - v.age) / .45f) * v.gain;
    }
    case SoundCue::IceFracture: {
        float tension = std::exp(-v.age * 2.3f);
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
        float decay = std::exp(-v.paramC * (snap ? 126.f : gas ? 32.f : 13.f));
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
