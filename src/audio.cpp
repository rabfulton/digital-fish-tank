#include "audio.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
namespace tank {
static constexpr std::array<float, 6> deepScaleHz = {146.83f, 164.81f, 174.61f, 220.00f, 233.08f, 293.66f}; // D Hirajoshi
static constexpr std::array<float, 8> shakuScaleHz = {220.00f, 233.08f, 293.66f, 329.63f,
                                                      349.23f, 440.00f, 466.16f, 587.33f}; // A3..D5 D Hirajoshi
static constexpr std::array<float, 8> glacialShakuHz = {293.66f, 329.63f, 369.99f, 440.00f,
                                                        493.88f, 587.33f, 659.25f, 739.99f}; // D4..F#5 open D major pentatonic
static float smoothstep01(float t) {
    t = clamp(t);
    return t * t * (3.f - 2.f * t);
}
// Quintic C2-continuous S-curve: zero slope AND zero curvature at 0 and 1 for imperceptible fade boundaries.
static float smootherstep01(float t) {
    t = clamp(t);
    return t * t * t * (t * (t * 6.f - 15.f) + 10.f);
}
void SoundscapeEngine::Svf::step(float v0, float cutoffHz, float q, float sampleRate, float &lp, float &bp,
                                 float &hp) {
    float g = std::tan(pi * std::clamp(cutoffHz / sampleRate, .0002f, .42f));
    float k = 1.f / std::max(.1f, q);
    float a1 = 1.f / (1.f + g * (g + k));
    float a2 = g * a1;
    float a3 = g * a2;
    float v3 = v0 - ic2eq;
    float v1 = a1 * ic1eq + a2 * v3;
    float v2 = ic2eq + a2 * ic1eq + a3 * v3;
    ic1eq = 2.f * v1 - ic1eq;
    ic2eq = 2.f * v2 - ic2eq;
    lp = v2;
    bp = v1;
    hp = v0 - k * v1 - v2;
}
float SoundscapeEngine::Allpass::step(float x, float g) {
    float delayed = buf[idx];
    float y = -g * x + delayed;
    buf[idx] = x + g * y;
    idx = (idx + 1) % delay;
    return y;
}
void SoundscapeEngine::UnderwaterReverb::init(float sampleRate) {
    float scale = sampleRate / 48000.f;
    apL1.delay = std::clamp(size_t(149 * scale), size_t(32), apL1.buf.size() - 1);
    apL2.delay = std::clamp(size_t(317 * scale), size_t(32), apL2.buf.size() - 1);
    apR1.delay = std::clamp(size_t(211 * scale), size_t(32), apR1.buf.size() - 1);
    apR2.delay = std::clamp(size_t(439 * scale), size_t(32), apR2.buf.size() - 1);
    constexpr std::array<size_t, 4> primes = {1777, 2357, 3209, 4271};
    for (size_t i = 0; i < 4; i++) {
        baseDelay[i] = std::clamp(size_t(primes[i] * scale), size_t(256), lines[i].size() - 32);
        lines[i].fill(0);
        writeIdx[i] = 0;
        dampState[i] = 0;
    }
}
void SoundscapeEngine::UnderwaterReverb::process(float inL, float inR, float &outL, float &outR,
                                                 float sampleRate, float damp, float fb, float modDepth) {
    float dL = apL2.step(apL1.step(inL, .52f), .48f);
    float dR = apR2.step(apR1.step(inR, .52f), .48f);
    constexpr std::array<float, 4> lfoRates = {.17f, .21f, .27f, .33f};
    std::array<float, 4> tap{};
    constexpr size_t mask = 8191;
    damp = clamp(damp, .12f, .85f);
    fb = clamp(fb, .4f, .91f);
    for (size_t i = 0; i < 4; i++) {
        lfoPhase[i] += 2 * pi * lfoRates[i] / sampleRate;
        if (lfoPhase[i] > 2 * pi)
            lfoPhase[i] -= 2 * pi;
        float mod = modDepth * std::sin(lfoPhase[i]);
        float delayF = float(baseDelay[i]) + mod;
        size_t dInt = size_t(delayF);
        float frac = delayF - float(dInt);
        size_t r0 = (writeIdx[i] - dInt) & mask;
        size_t r1 = (r0 - 1) & mask;
        float sample = lines[i][r0] * (1.f - frac) + lines[i][r1] * frac;
        // High-frequency absorption inside the reverb loop (dark in abyssal water, crisp under polar ice).
        dampState[i] += (sample - dampState[i]) * damp;
        tap[i] = dampState[i];
    }
    // Orthogonal 4x4 Hadamard mixing matrix (energy-preserving, lush non-metallic tail).
    float h0 = .5f * (tap[0] + tap[1] + tap[2] + tap[3]);
    float h1 = .5f * (tap[0] - tap[1] + tap[2] - tap[3]);
    float h2 = .5f * (tap[0] + tap[1] - tap[2] - tap[3]);
    float h3 = .5f * (tap[0] - tap[1] - tap[2] + tap[3]);
    lines[0][writeIdx[0]] = dL * .55f + h0 * fb;
    lines[1][writeIdx[1]] = dR * .55f + h1 * fb;
    lines[2][writeIdx[2]] = dL * .45f + h2 * fb;
    lines[3][writeIdx[3]] = dR * .45f + h3 * fb;
    for (size_t i = 0; i < 4; i++)
        writeIdx[i] = (writeIdx[i] + 1) & mask;
    outL = .55f * (tap[0] + tap[2]);
    outR = .55f * (tap[1] + tap[3]);
}
SoundscapeEngine::SoundscapeEngine(float sampleRate, uint32_t seed)
    : sr(std::max(16000.f, sampleRate)), rng(seed ? seed * 747796405u + 2891336453u : 0x9e3779b9u) {
    reverb.init(sr);
    // Start the slow ocean LFOs at organic non-zero phases per tank seed.
    bedPhase1 = (nextRandom() * .5f + .5f) * 2 * pi;
    bedPhase2 = (nextRandom() * .5f + .5f) * 2 * pi;
    bedPhase3 = (nextRandom() * .5f + .5f) * 2 * pi;
    bedPhase4 = (nextRandom() * .5f + .5f) * 2 * pi;
    bedPhase5 = (nextRandom() * .5f + .5f) * 2 * pi;
    bedPhase6 = (nextRandom() * .5f + .5f) * 2 * pi;
}
void SoundscapeEngine::setEnabled(bool e) {
    enabled.store(e, std::memory_order_relaxed);
}
void SoundscapeEngine::setPaused(bool p) {
    paused.store(p, std::memory_order_relaxed);
}
void SoundscapeEngine::setVolume(float v) {
    targetVolume.store(clamp(v), std::memory_order_relaxed);
}
void SoundscapeEngine::setClassMask(uint32_t mask) {
    enabledClasses.store(mask & allSoundClassesMask, std::memory_order_relaxed);
}
void SoundscapeEngine::setStartupFadeSeconds(float seconds) {
    startupFadeSec.store(std::max(0.f, seconds), std::memory_order_relaxed);
}
void SoundscapeEngine::setEnvironment(float currentStrength, float calmness, int biome) {
    envCurrent.store(clamp(currentStrength, 0.f, 2.5f), std::memory_order_relaxed);
    envCalmness.store(clamp(calmness), std::memory_order_relaxed);
    envBiome.store(biome, std::memory_order_relaxed);
}
void SoundscapeEngine::trigger(SoundCue cue, float pan, float intensity, float size, bool preview) {
    size_t head = qHead.load(std::memory_order_relaxed);
    size_t next = (head + 1) % queueSize;
    if (next == qTail.load(std::memory_order_acquire))
        return; // Drop gracefully if bursty; never block main thread.
    queue[head] = {cue, clamp(pan, -1.f, 1.f), clamp(intensity, .05f, 1.5f), clamp(size, .4f, 2.f), preview};
    qHead.store(next, std::memory_order_release);
}
void SoundscapeEngine::previewClass(SoundClass cls) {
    switch (cls) {
    case SoundClass::WaterBed:
        trigger(SoundCue::WaterBedPreview, 0.f, 1.f, 1.f, true);
        break;
    case SoundClass::DeepDrone:
        trigger(SoundCue::DeepDrone, 0.f, 1.f, 1.f, true);
        break;
    case SoundClass::WhaleCall:
        trigger(SoundCue::WhaleCall, -.15f, 1.f, 1.f, true);
        break;
    case SoundClass::IceResonance:
        trigger(SoundCue::IceResonance, .18f, 1.f, 1.f, true);
        break;
    case SoundClass::Shakuhachi:
        trigger(SoundCue::Shakuhachi, .12f, 1.f, 1.f, true);
        break;
    case SoundClass::Echolocation:
        trigger(SoundCue::Echolocation, -.2f, 1.f, 1.f, true);
        break;
    case SoundClass::MedusaGong:
        trigger(SoundCue::MedusaGong, .15f, 1.f, 1.f, true);
        break;
    case SoundClass::GlassTap:
        trigger(SoundCue::GlassTap, -.18f, 1.f, 1.f, true);
        break;
    case SoundClass::FeedDrop:
        trigger(SoundCue::FeedDrop, .15f, 1.f, 1.f, true);
        break;
    }
}
float SoundscapeEngine::nextRandom() {
    uint32_t x = rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng = x ? x : 0x9e3779b9u;
    return float(rng & 0xffffffu) / float(0x1000000u) * 2.f - 1.f;
}
float SoundscapeEngine::nextPink(std::array<float, 7> &b) {
    float white = nextRandom();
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
void SoundscapeEngine::drainQueue() {
    uint32_t mask = enabledClasses.load(std::memory_order_relaxed);
    size_t tail = qTail.load(std::memory_order_relaxed);
    while (tail != qHead.load(std::memory_order_acquire)) {
        SoundEvent ev = queue[tail];
        tail = (tail + 1) % queueSize;
        qTail.store(tail, std::memory_order_release);
        if (ev.cue == SoundCue::WaterBedPreview) {
            bedPreviewAge = 0.f;
            continue;
        }
        if (!ev.preview && (mask & soundClassBit(soundClassForCue(ev.cue))) == 0)
            continue;
        if (ev.cue == SoundCue::MedusaGong && !ev.preview) {
            if (gongCooldown > 0.f)
                continue;
            gongCooldown = 20.f + (nextRandom() * .5f + .5f) * 14.f;
        }
        spawnVoice(ev);
    }
}
void SoundscapeEngine::spawnVoice(const SoundEvent &ev) {
    Voice *slot = nullptr;
    for (auto &v : voices)
        if (!v.active) {
            slot = &v;
            break;
        }
    if (!slot) {
        // Steal the oldest snippet only if needed; preserve ongoing swells.
        float oldestAge = -1.f;
        for (auto &v : voices) {
            bool isSwell = v.cue == SoundCue::DeepDrone || v.cue == SoundCue::WhaleCall ||
                           v.cue == SoundCue::IceResonance || v.cue == SoundCue::Shakuhachi;
            if (!isSwell && v.age > oldestAge) {
                oldestAge = v.age;
                slot = &v;
            }
        }
    }
    if (!slot)
        return;
    *slot = {};
    slot->active = true;
    slot->preview = ev.preview;
    slot->biome = envBiome.load(std::memory_order_relaxed);
    slot->cue = ev.cue;
    slot->pan = clamp(ev.pan, -.85f, .85f);
    bool glacial = slot->biome == 1;
    float r0 = nextRandom() * .5f + .5f;
    float r1 = nextRandom() * .5f + .5f;
    switch (ev.cue) {
    case SoundCue::GlassTap:
        slot->duration = glacial ? 2.8f : 2.4f;
        slot->gain = (glacial ? .17f : .18f) * ev.intensity;
        slot->freq = (glacial ? 1460.f + r0 * 400.f : 1180.f + r0 * 300.f);
        slot->paramA = glacial ? 148.f + r1 * 28.f : 108.f + r1 * 24.f;
        break;
    case SoundCue::FeedDrop: {
        slot->duration = 1.6f;
        slot->gain = (glacial ? .22f : .24f) * ev.intensity;
        slot->freq = glacial ? 490.f + r0 * 130.f : 380.f + r0 * 100.f;
        if (glacial) {
            size_t noteIdx = size_t(r1 * glacialShakuHz.size()) % glacialShakuHz.size();
            slot->paramA = glacialShakuHz[noteIdx] * 1.5f;
        } else {
            size_t noteIdx = size_t(r1 * deepScaleHz.size()) % deepScaleHz.size();
            slot->paramA = deepScaleHz[noteIdx] * 2.f; // Soft harmonic bloom mist
        }
        break;
    }
    case SoundCue::MedusaGong: {
        // Larger medusae resonate deeper; Subglacial Vault uses a crystalline singing-bowl harmonic bloom.
        slot->duration = glacial ? 7.4f : 6.8f;
        slot->gain = (glacial ? .145f : .16f) * ev.intensity;
        float pitchScale = 1.f / std::sqrt(std::max(.5f, ev.size));
        if (glacial) {
            size_t noteIdx = size_t(r0 * 5) % 5;
            slot->freq = glacialShakuHz[noteIdx] * .58f * pitchScale;
            slot->paramA = .006f + r1 * .004f; // Subtle crystalline shimmer rather than heavy bronze sag
        } else {
            size_t noteIdx = size_t(r0 * 4) % 4;
            slot->freq = deepScaleHz[noteIdx] * .72f * pitchScale;
            slot->paramA = .024f + r1 * .012f; // Characteristic bronze pitch-sag bloom
        }
        break;
    }
    case SoundCue::Echolocation:
        slot->duration = 2.2f;
        slot->gain = (glacial ? .095f : .105f) * ev.intensity;
        slot->freq = glacial ? 1850.f + r0 * 800.f : 1350.f + r0 * 800.f;
        slot->clicksLeft = 4 + int(r1 * 4);
        slot->clickCount = slot->clicksLeft;
        slot->clickInterval = .115f + r0 * .035f;
        slot->clickTimer = 0.f;
        slot->paramA = (nextRandom() > 0 ? 1.f : -1.f) * .06f; // Gentle pan drift across echoes
        break;
    case SoundCue::DeepDrone:
        slot->duration = ev.preview ? 11.f : (24.f + r0 * 8.f);
        slot->gain = (glacial ? .15f : .20f) * ev.intensity;
        slot->freq = glacial ? (r1 > .5f ? 146.83f : 110.0f) : (r1 > .5f ? 73.42f : 55.0f);
        slot->paramA = 1.498f;                                      // Pure fifth upper voice
        slot->paramB = glacial ? 2.0f : (r0 > .5f ? 1.189f : 2.f); // Airy octave under ice vs dark minor 3rd
        break;
    case SoundCue::WhaleCall:
        slot->duration = 8.5f + r0 * 3.5f;
        slot->gain = (glacial ? .16f : .18f) * ev.intensity;
        slot->freq = glacial ? 132.f + r1 * 54.f : 108.f + r1 * 48.f;
        slot->paramA = 1.55f + r0 * .45f; // Arch peak multiplier
        slot->paramB = 2.4f + r1 * 1.1f;  // Subtle vocal vibrato Hz
        break;
    case SoundCue::IceResonance:
        slot->duration = glacial ? (7.2f + r0 * 2.8f) : (6.5f + r0 * 2.6f);
        slot->gain = (glacial ? .135f : .13f) * ev.intensity;
        slot->freq = glacial ? (620.f + r0 * 300.f) : (490.f + r0 * 210.f);
        slot->paramA = glacial ? (190.f + r1 * 95.f) : (115.f + r1 * 55.f);
        slot->paramB = glacial ? (r1 > .5f ? 1.5f : 2.0f) : (1.48f + r1 * .24f);
        break;
    case SoundCue::Shakuhachi: {
        // Choose an expressive phrase archetype (avoiding immediate repeats).
        // In The Subglacial Vault, use purer, higher, airy D-major pentatonic tones with whisper-light breath.
        int style = int(r0 * 4.f) % 4;
        if (style == lastShakuStyle)
            style = (style + 1) % 4;
        lastShakuStyle = style;
        float r2 = nextRandom() * .5f + .5f;
        slot->gain = (glacial ? .31f : .36f) * ev.intensity;
        slot->paramA = glacial ? (3.2f + r1 * .7f) : (3.8f + r1 * .9f); // Gentle yuri vibrato Hz
        slot->bore.fill(0);
        slot->jet.fill(0);
        slot->boreIdx = 0;
        slot->jetIdx = 0;
        slot->boreLp = 0;
        slot->dcX = 0;
        slot->dcY = 0;
        if (glacial) {
            if (style == 0) {
                size_t i0 = 1 + size_t(r1 * 5) % 5; // E4..D5 luminous airy register
                float f0 = glacialShakuHz[i0];
                float dur = 6.0f + r2 * 2.0f;
                slot->segmentCount = 1;
                slot->segments[0] = {0.f, dur, f0, f0 * (1.008f + .006f * r2), .94f, .44f, 0.f};
                slot->duration = dur + .4f;
                slot->freq = f0;
            } else if (style == 1) {
                size_t i0 = size_t(r1 * 5) % 5;
                size_t i1 = std::min(glacialShakuHz.size() - 1, i0 + (r2 > .45f ? size_t(2) : size_t(1)));
                float f0 = glacialShakuHz[i0], f1 = glacialShakuHz[i1];
                float d0 = 4.2f + r2 * .8f;
                float d1 = 4.8f + r1 * 1.1f;
                slot->segmentCount = 2;
                slot->segments[0] = {0.f, d0, f0, f0 * 1.004f, .90f, .48f, 0.f};
                slot->segments[1] = {d0 - .70f, d0 - .70f + d1, f1 * .994f, f1, .96f, .42f, 0.f};
                slot->duration = slot->segments[1].tEnd + .4f;
                slot->freq = f0;
            } else if (style == 2) {
                size_t i0 = 2 + size_t(r1 * 4) % 4; // F#4..D5
                size_t i1 = i0 > 1 ? i0 - 2 : i0 + 1;
                float f0 = glacialShakuHz[i0], f1 = glacialShakuHz[i1];
                float d0 = 4.0f + r2 * .7f;
                float ma = .80f + r1 * .55f;
                float d1 = 4.6f + r2 * 1.0f;
                slot->segmentCount = 2;
                slot->segments[0] = {0.f, d0, f0, f0 * .995f, .95f, .42f, 1.06f}; // Delicate crystal grace
                slot->segments[1] = {d0 + ma, d0 + ma + d1, f1, f1 * .996f, .86f, .48f, 0.f};
                slot->duration = slot->segments[1].tEnd + .4f;
                slot->freq = f0;
            } else {
                // Floating airy two-voice polar breath: warm mid tone answered by a pure high crystalline note.
                size_t i0 = size_t(r1 * 4) % 4;     // D4..A4
                size_t i1 = 4 + size_t(r2 * 4) % 4; // B4..F#5
                float f0 = glacialShakuHz[i0], f1 = glacialShakuHz[i1];
                float d0 = 3.8f + r2 * .7f;
                float ma = .65f + r1 * .45f;
                float d1 = 5.0f + r2 * 1.0f;
                slot->segmentCount = 2;
                slot->segments[0] = {0.f, d0, f0, f0 * 1.006f, .84f, .54f, 0.f};
                slot->segments[1] = {d0 + ma, d0 + ma + d1, f1, f1 * .996f, .96f, .38f, 1.045f};
                slot->duration = slot->segments[1].tEnd + .4f;
                slot->freq = f0;
            }
        } else if (style == 0) {
            size_t i0 = 1 + size_t(r1 * 5) % 5; // Bb3..A4 warm contemplative register
            float f0 = shakuScaleHz[i0];
            float dur = 6.2f + r2 * 2.0f;
            slot->segmentCount = 1;
            slot->segments[0] = {0.f, dur, f0, f0 * (.94f - .02f * r2), .85f, 1.05f, 0.f};
            slot->duration = dur + .4f;
            slot->freq = f0;
        } else if (style == 1) {
            size_t i0 = 1 + size_t(r1 * 4) % 4;
            size_t i1 = std::min(shakuScaleHz.size() - 1, i0 + (r2 > .45f ? size_t(2) : size_t(1)));
            float f0 = shakuScaleHz[i0], f1 = shakuScaleHz[i1];
            float d0 = 4.4f + r2 * .8f;
            float d1 = 4.8f + r1 * 1.1f;
            slot->segmentCount = 2;
            slot->segments[0] = {0.f, d0, f0, f0 * .985f, .76f, 1.12f, 0.f};
            slot->segments[1] = {d0 - .75f, d0 - .75f + d1, f1 * .97f, f1 * .95f, .90f, .95f, 0.f};
            slot->duration = slot->segments[1].tEnd + .4f;
            slot->freq = f0;
        } else if (style == 2) {
            size_t i0 = 2 + size_t(r1 * 4) % 4; // D4..Bb4
            size_t i1 = i0 > 1 ? i0 - 2 : i0 + 1;
            float f0 = shakuScaleHz[i0], f1 = shakuScaleHz[i1];
            float d0 = 4.0f + r2 * .7f;
            float ma = .75f + r1 * .55f; // Living stillness (ma) while reverb breathes
            float d1 = 4.6f + r2 * 1.0f;
            slot->segmentCount = 2;
            slot->segments[0] = {0.f, d0, f0, f0 * .975f, .88f, 1.0f, 1.12f}; // Subtle atari grace
            slot->segments[1] = {d0 + ma, d0 + ma + d1, f1, f1 * .95f, .68f, 1.22f, 0.f};
            slot->duration = slot->segments[1].tEnd + .4f;
            slot->freq = f0;
        } else {
            size_t i0 = 1 + size_t(r1 * 3) % 3;
            size_t i1 = 4 + size_t(r2 * 4) % 4; // Fragile upper kan answer (F4..D5)
            float f0 = shakuScaleHz[i0], f1 = shakuScaleHz[i1];
            float d0 = 3.5f + r2 * .7f;
            float ma = .55f + r1 * .45f;
            float d1 = 4.9f + r2 * 1.1f;
            slot->segmentCount = 2;
            slot->segments[0] = {0.f, d0, f0 * .97f, f0 * 1.03f, .14f, 1.65f, 0.f}; // Muraiki breath gust
            slot->segments[1] = {d0 + ma, d0 + ma + d1, f1, f1 * .965f, .86f, 1.05f, 1.07f};
            slot->duration = slot->segments[1].tEnd + .4f;
            slot->freq = f0;
        }
        slot->lastPitch = slot->freq;
        break;
    }
    case SoundCue::WaterBedPreview:
        slot->active = false;
        break;
    }
}
void SoundscapeEngine::updateDirector(float dt) {
    uint32_t mask = enabledClasses.load(std::memory_order_relaxed);
    gongCooldown = std::max(0.f, gongCooldown - dt);
    swellTimer -= dt;
    snippetTimer -= dt;
    int activeSwells = 0;
    for (const auto &v : voices)
        if (v.active && (v.cue == SoundCue::DeepDrone || v.cue == SoundCue::WhaleCall ||
                         v.cue == SoundCue::IceResonance || v.cue == SoundCue::Shakuhachi))
            activeSwells++;
    // Never busy: at most one autonomous swell overlapping gently, with long quiet gaps.
    // Shakuhachi carries extra meditative weight (36%) alongside drone, whale, and sub-ice swells.
    if (swellTimer <= 0.f) {
        if (activeSwells == 0) {
            struct Candidate {
                int kind;
                SoundClass cls;
                SoundCue cue;
                float weight;
            };
            int curBiome = envBiome.load(std::memory_order_relaxed);
            std::array<Candidate, 4> swells{{
                {0, SoundClass::DeepDrone, SoundCue::DeepDrone, curBiome == 1 ? .10f : .24f},
                {1, SoundClass::WhaleCall, SoundCue::WhaleCall, curBiome == 1 ? .18f : .22f},
                {2, SoundClass::IceResonance, SoundCue::IceResonance, curBiome == 1 ? .34f : .18f},
                {3, SoundClass::Shakuhachi, SoundCue::Shakuhachi, curBiome == 1 ? .38f : .36f},
            }};
            float totalWeight = 0.f;
            int enabledCount = 0;
            for (const auto &c : swells)
                if (mask & soundClassBit(c.cls))
                    enabledCount++;
            for (const auto &c : swells) {
                if ((mask & soundClassBit(c.cls)) == 0)
                    continue;
                if (enabledCount > 1 && c.kind == lastSwellKind)
                    continue;
                totalWeight += c.weight;
            }
            if (totalWeight > 0.f) {
                float pick = (nextRandom() * .5f + .5f) * totalWeight;
                const Candidate *chosen = nullptr;
                for (const auto &c : swells) {
                    if ((mask & soundClassBit(c.cls)) == 0)
                        continue;
                    if (enabledCount > 1 && c.kind == lastSwellKind)
                        continue;
                    chosen = &c;
                    pick -= c.weight;
                    if (pick <= 0.f)
                        break;
                }
                if (chosen) {
                    lastSwellKind = chosen->kind;
                    float pan = nextRandom() * .55f;
                    float intensity = .78f + (nextRandom() * .5f + .5f) * .26f;
                    spawnVoice({chosen->cue, pan, intensity, 1.f, false});
                }
                swellTimer = 18.f + (nextRandom() * .5f + .5f) * 16.f;
            } else {
                swellTimer = 6.f;
            }
        } else {
            swellTimer = 5.f;
        }
    }
    // Rare, understated autonomous echolocation drifting distantly through the deep reverb.
    if (snippetTimer <= 0.f) {
        if (mask & soundClassBit(SoundClass::Echolocation)) {
            float pan = nextRandom() * .65f;
            spawnVoice({SoundCue::Echolocation, pan, .72f + (nextRandom() * .5f + .5f) * .28f, 1.f, false});
        }
        snippetTimer = 34.f + (nextRandom() * .5f + .5f) * 34.f;
    }
}
void SoundscapeEngine::render(float *interleavedStereo, size_t frames) {
    if (!interleavedStereo || frames == 0)
        return;
    drainQueue();
    float dtBlock = float(frames) / sr;
    bool runAudio = enabled.load(std::memory_order_relaxed) && !paused.load(std::memory_order_relaxed);
    float desiredGain = runAudio ? targetVolume.load(std::memory_order_relaxed) : 0.f;
    if (runAudio)
        updateDirector(dtBlock);
    float targetCur = envCurrent.load(std::memory_order_relaxed);
    float targetCalm = envCalmness.load(std::memory_order_relaxed);
    int curBiome = envBiome.load(std::memory_order_relaxed);
    // Subglacial Vault (1) = crisp crystalline ice acoustics; Kraken's Lair (3) = lively resonant sea-cave acoustics.
    float targetGlacial = curBiome == 1 ? 1.f : (curBiome == 3 ? .42f : 0.f);
    uint32_t mask = enabledClasses.load(std::memory_order_relaxed);
    bool bedEnabled = (mask & soundClassBit(SoundClass::WaterBed)) != 0;
    float fadeDur = startupFadeSec.load(std::memory_order_relaxed);
    float gainCoeff = 1.f - std::exp(-1.f / (sr * .06f));
    float bedCoeff = 1.f - std::exp(-1.f / (sr * .35f));
    float envCoeff = 1.f - std::exp(-1.f / (sr * .4f));
    float biomeCoeff = 1.f - std::exp(-1.f / (sr * 1.2f));
    float invSr = 1.f / sr;

    for (size_t i = 0; i < frames; i++) {
        smoothGain += (desiredGain - smoothGain) * gainCoeff;
        smoothCurrent += (targetCur - smoothCurrent) * envCoeff;
        smoothCalm += (targetCalm - smoothCalm) * envCoeff;
        smoothGlacial += (targetGlacial - smoothGlacial) * biomeCoeff;
        if (smoothGain < 1e-5f && desiredGain < 1e-5f) {
            interleavedStereo[i * 2] = 0.f;
            interleavedStereo[i * 2 + 1] = 0.f;
            continue;
        }
        if (runAudio && fadeDur > 0.f && startupAge < fadeDur)
            startupAge = std::min(fadeDur, startupAge + invSr);
        float startupGain = fadeDur > 1e-4f ? smoothstep01(startupAge / fadeDur) : 1.f;

        float bedPreviewEnv = 0.f;
        if (bedPreviewAge >= 0.f) {
            bedPreviewAge += invSr;
            constexpr float previewDur = 4.6f;
            if (bedPreviewAge >= previewDur) {
                bedPreviewAge = -1.f;
            } else {
                float pu = bedPreviewAge / previewDur;
                bedPreviewEnv = smoothstep01(pu / .22f) * smoothstep01((1.f - pu) / .35f);
            }
        }
        float desiredBed = bedEnabled ? 1.f : 0.f;
        smoothBedGain += (desiredBed - smoothBedGain) * bedCoeff;
        float bedGain = std::max(smoothBedGain * startupGain, bedPreviewEnv * 1.15f);

        // Layer 1: Slowly evolving deep-ocean bed (multi-timescale loudness, frequency & texture drift).
        // Six independent wrapped LFOs with irrational-ish periods (37s, 59s, 73s, 83s, 113s, 149s) — zero wrap jumps.
        bedPhase1 += 2 * pi * (1.f / 37.f) * invSr;
        bedPhase2 += 2 * pi * (1.f / 59.f) * invSr;
        bedPhase3 += 2 * pi * (1.f / 83.f) * invSr;
        bedPhase4 += 2 * pi * (1.f / 113.f) * invSr;
        bedPhase5 += 2 * pi * (1.f / 149.f) * invSr;
        bedPhase6 += 2 * pi * (1.f / 73.f) * invSr;
        if (bedPhase1 > 2 * pi)
            bedPhase1 -= 2 * pi;
        if (bedPhase2 > 2 * pi)
            bedPhase2 -= 2 * pi;
        if (bedPhase3 > 2 * pi)
            bedPhase3 -= 2 * pi;
        if (bedPhase4 > 2 * pi)
            bedPhase4 -= 2 * pi;
        if (bedPhase5 > 2 * pi)
            bedPhase5 -= 2 * pi;
        if (bedPhase6 > 2 * pi)
            bedPhase6 -= 2 * pi;

        float nL = nextPink(pinkL), nR = nextPink(pinkR);
        float lp1L, bp1L, hp1L, lp1R, bp1R, hp1R;
        float lp2L, bp2L, hp2L, lp2R, bp2R, hp2R;
        float lp3L, bp3L, hp3L, lp3R, bp3R, hp3R;

        // Slow ocean tide gently breathes overall bed loudness between ~0.48x and ~1.18x over minutes.
        float tideA = .5f + .5f * std::sin(bedPhase3);
        float tideB = .5f + .5f * std::sin(bedPhase5 + 1.3f);
        float oceanTide = .48f + .70f * (.65f * tideA + .35f * tideB);
        float curMod = (.72f + .32f * smoothCurrent) * (1.08f - .16f * smoothCalm);

        // Drifting low pressure rumble, stereo-breathing mid wash, and subtle silk-current texture.
        // In The Subglacial Vault (smoothGlacial -> 1), lighten low rumble and open into sunlit airy polar shimmer.
        float lowCut = (94.f + 46.f * std::sin(bedPhase1) + 14.f * std::sin(bedPhase4)) * curMod *
                       mix(1.f, 1.35f, smoothGlacial);
        float midDrift = .16f * std::sin(bedPhase2);
        float midBase = (255.f + 125.f * std::sin(bedPhase6 + .8f) + 35.f * std::sin(bedPhase5)) * curMod *
                        mix(1.f, 1.65f, smoothGlacial);
        float midQ = 1.15f + .85f * (.5f + .5f * std::sin(bedPhase4 + .6f));
        float silkCut = (740.f + 320.f * std::sin(bedPhase4 + 2.1f)) * curMod *
                        mix(1.f, 2.15f, smoothGlacial);
        float silkAmt = std::pow(std::max(0.f, .5f + .5f * std::sin(bedPhase4 - .4f)), 2.2f) *
                        mix(.048f, .078f, smoothGlacial);

        bedLowL.step(nL, lowCut, .85f, sr, lp1L, bp1L, hp1L);
        bedLowR.step(nR, lowCut * (1.f + .06f * std::sin(bedPhase3)), .85f, sr, lp1R, bp1R, hp1R);
        bedMidL.step(nL, midBase * (1.f + midDrift), midQ, sr, lp2L, bp2L, hp2L);
        bedMidR.step(nR, midBase * (1.f - midDrift), midQ, sr, lp2R, bp2R, hp2R);
        bedHighL.step(nL, silkCut, 2.0f, sr, lp3L, bp3L, hp3L);
        bedHighR.step(nR, silkCut * 1.07f, 2.0f, sr, lp3R, bp3R, hp3R);

        // Slowly morphing harmonic floor: abyssal D1/A1/E2 vs lighter sunlit polar D2/A2/E3 shimmer.
        subPhase1 += 2 * pi * 36.71f * invSr;
        subPhase2 += 2 * pi * 55.0f * invSr;
        subPhase3 += 2 * pi * 82.41f * invSr;
        iceSubPhase1 += 2 * pi * 73.42f * invSr;
        iceSubPhase2 += 2 * pi * 110.0f * invSr;
        iceSubPhase3 += 2 * pi * 164.81f * invSr;
        if (subPhase1 > 2 * pi)
            subPhase1 -= 2 * pi;
        if (subPhase2 > 2 * pi)
            subPhase2 -= 2 * pi;
        if (subPhase3 > 2 * pi)
            subPhase3 -= 2 * pi;
        if (iceSubPhase1 > 2 * pi)
            iceSubPhase1 -= 2 * pi;
        if (iceSubPhase2 > 2 * pi)
            iceSubPhase2 -= 2 * pi;
        if (iceSubPhase3 > 2 * pi)
            iceSubPhase3 -= 2 * pi;
        float subShift = .5f + .5f * std::sin(bedPhase5);
        float deepSub = (std::sin(subPhase1) * (.55f + .2f * (1.f - subShift)) +
                         std::sin(subPhase2) * (.25f + .2f * subShift) +
                         std::sin(subPhase3) * (.14f * tideA)) *
                        (.012f + .014f * tideA);
        float glacialSub = (std::sin(iceSubPhase1) * (.48f + .18f * (1.f - subShift)) +
                            std::sin(iceSubPhase2) * (.32f + .18f * subShift) +
                            std::sin(iceSubPhase3) * (.22f * tideA)) *
                           (.007f + .009f * tideA);
        float subFloor = mix(deepSub, glacialSub, smoothGlacial);
        // Gentle stereo sway of the ocean current wash.
        float sway = .14f * std::sin(bedPhase2 + 1.1f);
        float lowWeight = mix(.24f, .105f, smoothGlacial);
        float midWeight = mix(.085f, .078f, smoothGlacial);
        float bedL = (lp1L * lowWeight * (1.f - sway) + bp2L * midWeight + bp3L * silkAmt + subFloor) * oceanTide;
        float bedR = (lp1R * lowWeight * (1.f + sway) + bp2R * midWeight + bp3R * silkAmt + subFloor) * oceanTide;

        float dryL = bedL * bedGain;
        float dryR = bedR * bedGain;
        float silkRev = mix(.8f, 1.35f, smoothGlacial);
        float revInL = (bp2L * .055f + bp3L * silkAmt * silkRev) * oceanTide * bedGain;
        float revInR = (bp2R * .055f + bp3R * silkAmt * silkRev) * oceanTide * bedGain;

        // Layer 2 & 3: Active Snippets & Swells.
        for (auto &v : voices) {
            if (!v.active)
                continue;
            v.age += invSr;
            if (v.age >= v.duration) {
                v.active = false;
                continue;
            }
            float u = v.age / v.duration;
            float sample = 0.f;
            float wetSend = .7f;

            switch (v.cue) {
            case SoundCue::GlassTap: {
                // Crisp icy crystal modal partials + subtle muted tank-glass thump (brighter under ice).
                bool g = v.biome == 1;
                float envHigh = (1.f - std::exp(-v.age * 420.f)) * std::exp(-v.age * (g ? 1.7f : 2.1f));
                float envHi2 = (1.f - std::exp(-v.age * 420.f)) * std::exp(-v.age * (g ? 3.1f : 3.8f));
                float envThump = (1.f - std::exp(-v.age * 280.f)) * std::exp(-v.age * 28.f);
                v.phases[0] += 2 * pi * v.freq * invSr;
                v.phases[1] += 2 * pi * (v.freq * 2.756f) * invSr;
                v.phases[2] += 2 * pi * (v.freq * 5.404f) * invSr;
                v.phases[3] += 2 * pi * v.paramA * invSr;
                sample = (std::sin(v.phases[0]) * .62f * envHigh + std::sin(v.phases[1]) * .26f * envHi2 +
                          std::sin(v.phases[2]) * (g ? .12f : .09f) * envHi2 +
                          std::sin(v.phases[3]) * (g ? .14f : .32f) * envThump) *
                         v.gain;
                wetSend = g ? .92f : .88f;
                break;
            }
            case SoundCue::FeedDrop: {
                // Minnaert resonant bubble chirp (upward pitch rise) + gentle harmonic shimmer.
                float dropEnv = v.age < .14f ? std::sin(clamp(v.age / .14f) * pi) * std::exp(-v.age * 14.f) : 0.f;
                float dropFreq = v.freq * std::exp(std::min(v.age, .14f) * 6.4f);
                v.phases[0] += 2 * pi * dropFreq * invSr;
                float mistEnv = (1.f - std::exp(-v.age * 9.f)) * std::exp(-v.age * 2.4f);
                v.phases[1] += 2 * pi * v.paramA * invSr;
                v.phases[2] += 2 * pi * (v.paramA * 1.5f) * invSr;
                sample = (std::sin(v.phases[0]) * .65f * dropEnv +
                          (std::sin(v.phases[1]) * .36f + std::sin(v.phases[2]) * .18f) * mistEnv) *
                         v.gain;
                wetSend = .85f;
                break;
            }
            case SoundCue::MedusaGong: {
                // Soft-attack distant bronze gong (deep ocean) or pure crystal singing-bowl bloom (Subglacial Vault).
                bool g = v.biome == 1;
                float attack = smootherstep01(v.age / .48f);
                float pitchSag = 1.f + v.paramA * std::exp(-v.age * 1.6f);
                const std::array<float, 5> ratios =
                    g ? std::array<float, 5>{1.f, 2.f, 2.756f, 3.98f, 5.404f}
                      : std::array<float, 5>{1.f, 1.41f, 1.87f, 2.38f, 3.07f};
                const std::array<float, 5> amps =
                    g ? std::array<float, 5>{.60f, .24f, .14f, .07f, .04f}
                      : std::array<float, 5>{.55f, .28f, .17f, .10f, .06f};
                const std::array<float, 5> decays =
                    g ? std::array<float, 5>{.40f, .62f, .95f, 1.45f, 2.1f}
                      : std::array<float, 5>{.46f, .70f, 1.05f, 1.45f, 2.0f};
                float sum = 0.f;
                for (size_t k = 0; k < 5; k++) {
                    v.phases[k] += 2 * pi * v.freq * ratios[k] * (k == 0 ? pitchSag : 1.f) * invSr;
                    sum += std::sin(v.phases[k]) * amps[k] * std::exp(-v.age * decays[k]);
                }
                float tailFade = smootherstep01((1.f - u) / .22f);
                sample = sum * attack * tailFade * v.gain;
                wetSend = g ? .95f : .93f;
                break;
            }
            case SoundCue::Echolocation: {
                // Distant, understated series of sonar clicks swelling softly into and out of water.
                bool g = v.biome == 1;
                v.clickTimer -= invSr;
                if (v.clicksLeft > 0 && v.clickTimer <= 0.f) {
                    int fired = v.clickCount - v.clicksLeft;
                    float arch = std::sin(pi * (float(fired) + .5f) / float(std::max(1, v.clickCount)));
                    v.phases[1] = .35f + .65f * arch; // Soft onset and taper across the burst
                    v.phases[0] = 0.f;
                    v.clicksLeft--;
                    v.clickInterval = std::max(.058f, v.clickInterval * .92f);
                    v.clickTimer = v.clickInterval * (.92f + (nextRandom() * .5f + .5f) * .16f);
                    v.pan = clamp(v.pan + v.paramA, -.85f, .85f);
                }
                float clickEnv = v.phases[1];
                v.phases[1] *= std::exp(-invSr * 440.f);
                float cFreq = v.freq * (1.f + .12f * float(v.clickCount - v.clicksLeft) / std::max(1, v.clickCount));
                v.phases[0] += 2 * pi * cFreq * invSr;
                float impulse = (std::sin(v.phases[0]) + (g ? .14f : .28f) * nextRandom()) * clickEnv;
                float lp, bp, hp;
                v.filterA.step(impulse, cFreq, g ? 4.4f : 3.6f, sr, lp, bp, hp);
                sample = bp * 1.25f * v.gain;
                wetSend = .96f;
                break;
            }
            case SoundCue::DeepDrone: {
                // Slow deep-water synth swell (dark abyssal vs translucent airy polar fifth/octave pad).
                bool g = v.biome == 1;
                float fadeIn = smootherstep01(v.age / (v.duration * .36f));
                float fadeOut = smootherstep01((v.duration - v.age) / (v.duration * .42f));
                float env = fadeIn * fadeOut;
                v.phases[0] += 2 * pi * v.freq * invSr;
                v.phases[1] += 2 * pi * (v.freq * 1.003f) * invSr;
                v.phases[2] += 2 * pi * (v.freq * v.paramA) * invSr;
                v.phases[3] += 2 * pi * (v.freq * v.paramB * .998f) * invSr;
                float raw;
                if (g) {
                    float s0 = std::sin(v.phases[0]) * .50f + std::sin(v.phases[1]) * .35f;
                    float s2 = std::sin(v.phases[2]) * .42f + std::sin(v.phases[3]) * .26f;
                    raw = (s0 * .65f + s2 * .60f) * env;
                } else {
                    float s0 = std::tanh((std::sin(v.phases[0]) + .45f * std::sin(2 * v.phases[0])) * 1.35f);
                    float s1 = std::tanh((std::sin(v.phases[1]) + .4f * std::sin(2 * v.phases[1])) * 1.25f);
                    float s2 = std::sin(v.phases[2]) * .45f + std::sin(v.phases[3]) * .25f;
                    raw = (s0 * .42f + s1 * .38f + s2) * env;
                }
                float cutoff = g ? (140.f + 460.f * env) : (72.f + 265.f * env);
                float lp, bp, hp;
                v.filterA.step(raw, cutoff, g ? .9f : 1.3f, sr, lp, bp, hp);
                sample = lp * v.gain;
                wetSend = g ? .88f : .80f;
                break;
            }
            case SoundCue::WhaleCall: {
                // Slow mournful arching pitch contour materializing gently out of deep water.
                float fadeIn = smootherstep01(v.age / 2.4f);
                float fadeOut = smootherstep01((v.duration - v.age) / 2.8f);
                float env = fadeIn * fadeOut;
                float arch = std::sin(std::pow(u, .84f) * pi);
                float vibrato = 1.f + .012f * std::sin(2 * pi * v.paramB * v.age);
                float pitch = v.freq * (1.f + (v.paramA - 1.f) * arch) * vibrato;
                v.phases[0] += 2 * pi * pitch * invSr;
                if (v.phases[0] > 2 * pi)
                    v.phases[0] -= 2 * pi;
                float exciter = std::tanh(std::sin(v.phases[0]) * 1.6f + .55f * std::sin(2 * v.phases[0]) +
                                          .28f * std::sin(3 * v.phases[0])) +
                                nextRandom() * .04f;
                float lp1, bp1, hp1, lp2, bp2, hp2;
                v.filterA.step(exciter, 185.f + (85.f + 210.f * arch) * env, 3.2f, sr, lp1, bp1, hp1);
                v.filterB.step(exciter, 480.f + (160.f + 320.f * arch) * env, 3.8f, sr, lp2, bp2, hp2);
                sample = (bp1 * .75f + bp2 * .42f) * env * v.gain;
                wetSend = .93f;
                break;
            }
            case SoundCue::IceResonance: {
                // Descending Antarctic under-ice FM sweep (cleaner harmonic shimmer in Subglacial Vault).
                bool g = v.biome == 1;
                float fadeIn = smootherstep01(v.age / 2.1f);
                float fadeOut = smootherstep01((v.duration - v.age) / 2.5f);
                float env = fadeIn * fadeOut;
                float sweep = v.freq * std::pow(v.paramA / v.freq, std::pow(u, .82f));
                float fmIndex = (g ? (.10f + .85f * fadeIn) : (.15f + 1.35f * fadeIn)) * (1.f - .78f * u);
                v.phases[1] += 2 * pi * (sweep * v.paramB) * invSr;
                v.phases[0] += 2 * pi * sweep * invSr;
                float carrier = std::sin(v.phases[0] + fmIndex * std::sin(v.phases[1]));
                if (g) {
                    v.phases[2] += 2 * pi * (sweep * 2.f) * invSr;
                    if (v.phases[2] > 2 * pi)
                        v.phases[2] -= 2 * pi;
                    carrier = carrier * .82f + std::sin(v.phases[2]) * .22f * env;
                }
                float lp, bp, hp;
                float cut = g ? (620.f + 1150.f * env) * (1.f - .28f * u) : (420.f + 680.f * env) * (1.f - .38f * u);
                v.filterA.step(carrier, cut, g ? .95f : 1.15f, sr, lp, bp, hp);
                sample = lp * env * v.gain;
                wetSend = g ? .96f : .94f;
                break;
            }
            case SoundCue::Shakuhachi: {
                // Expressive multi-gesture Japanese shakuhachi:
                // Deep biomes: hollow bamboo wind (muraiki/ro-on) -> woody waveguide tone -> meri bend.
                // Subglacial Vault: purer, cleaner, luminous crystalline flute tone floating in airy ice reverb.
                bool g = v.biome == 1;
                float breathLevel = 0.f, toneLevel = 0.f, breathWeight = 0.f;
                float pitchWeighted = 0.f, pitchWeightSum = 0.f;
                float bendBrightness = 0.f;
                for (int s = 0; s < v.segmentCount; s++) {
                    const auto &seg = v.segments[size_t(s)];
                    if (v.age < seg.tStart || v.age > seg.tEnd)
                        continue;
                    float segAge = v.age - seg.tStart;
                    float segDur = std::max(.2f, seg.tEnd - seg.tStart);
                    float su = segAge / segDur;
                    // Breath leads in first and lingers last; tone blooms inside the breath (zero abrupt onset).
                    float bEnv = smootherstep01(su / .26f) * smootherstep01((1.f - su) / .38f);
                    float tEnv = smootherstep01((su - (g ? .08f : .11f)) / (g ? .26f : .30f)) *
                                 smootherstep01((.90f - su) / .33f) * seg.tonePeak;
                    // Smooth meri/kari pitch bend over the phrase + optional delicate 'atari' finger-grace tap.
                    float bendU = smootherstep01(su);
                    float segPitch = seg.freqStart + (seg.freqEnd - seg.freqStart) * bendU;
                    if (seg.graceRatio > 0.f && segAge < .22f) {
                        float gr = 1.f - smootherstep01(segAge / .16f);
                        segPitch *= 1.f + (seg.graceRatio - 1.f) * gr;
                    }
                    // Gentle yuri (slow head-nod vibrato) waking softly once the tone settles.
                    float yuriAmt = (g ? .0055f : .008f) * smootherstep01((su - .22f) / .28f) *
                                    smootherstep01((1.f - su) / .25f);
                    segPitch *= 1.f + yuriAmt * std::sin(2 * pi * v.paramA * segAge);
                    float w = bEnv + .001f;
                    pitchWeighted += segPitch * w;
                    pitchWeightSum += w;
                    breathLevel = std::max(breathLevel, bEnv);
                    toneLevel = std::max(toneLevel, tEnv);
                    breathWeight = std::max(breathWeight, bEnv * seg.breathAmt);
                    bendBrightness = std::max(bendBrightness, (seg.freqEnd >= seg.freqStart ? 1.f : .55f) * tEnv);
                }
                float targetPitch = pitchWeightSum > 0.f ? (pitchWeighted / pitchWeightSum) : v.lastPitch;
                // Smooth 18ms portamento slew prevents any pitch step click across overlapping suri glides.
                v.lastPitch += (targetPitch - v.lastPitch) * (1.f - std::exp(-invSr / .018f));
                float pitch = std::clamp(v.lastPitch, 140.f, 960.f);

                float boreDelayF = std::clamp(sr / pitch - 1.5f, 16.f, float(v.bore.size() - 4));
                size_t bdInt = size_t(boreDelayF);
                float bdFrac = boreDelayF - float(bdInt);
                size_t br0 = (v.boreIdx + v.bore.size() - bdInt) % v.bore.size();
                size_t br1 = (br0 + v.bore.size() - 1) % v.bore.size();
                float boreOut = v.bore[br0] * (1.f - bdFrac) + v.bore[br1] * bdFrac;
                v.boreLp += (boreOut - v.boreLp) * (g ? .50f : .38f);
                float refl = v.boreLp - v.dcX + .994f * v.dcY;
                v.dcX = v.boreLp;
                v.dcY = refl;

                float rawAir = nextRandom();
                // 1) Tuned bamboo air-column cavity (hollow pitched wind even at zero waveguide tone).
                float lpCav, bpCav, hpCav;
                v.filterA.step(rawAir, pitch, g ? 11.f : 7.5f, sr, lpCav, bpCav, hpCav);
                // 2) Embouchure edge-tone air hiss (utaguchi breath texture).
                float lpAir, bpAir, hpAir;
                v.filterB.step(rawAir, pitch * 2.55f, g ? 2.1f : 1.45f, sr, lpAir, bpAir, hpAir);

                // Keep waveguide smoothly oscillating whenever a breath is active; gate output via toneLevel
                // so there is NEVER a sudden Hopf bifurcation jump when transitioning breath -> tone.
                float drive = smootherstep01(breathLevel / .12f);
                float pressure = drive * (.86f + .04f * toneLevel + (g ? .045f : .12f) * bpAir);
                float jetIn = pressure - .50f * refl;
                float jetDelayF = std::clamp(boreDelayF * .48f, 4.f, float(v.jet.size() - 4));
                size_t jdInt = size_t(jetDelayF);
                float jdFrac = jetDelayF - float(jdInt);
                size_t jr0 = (v.jetIdx + v.jet.size() - jdInt) % v.jet.size();
                size_t jr1 = (jr0 + v.jet.size() - 1) % v.jet.size();
                float jetDelayed = v.jet[jr0] * (1.f - jdFrac) + v.jet[jr1] * jdFrac;
                v.jet[v.jetIdx] = jetIn;
                v.jetIdx = (v.jetIdx + 1) % v.jet.size();
                float x = clamp(jetDelayed, -1.f, 1.f);
                float jetNonlin = clamp(x * (x * x - 1.f), -1.f, 1.f);
                v.bore[v.boreIdx] = clamp(drive * (.92f * jetNonlin + .52f * refl), -1.5f, 1.5f);
                v.boreIdx = (v.boreIdx + 1) % v.bore.size();

                float sig;
                if (g) {
                    // Pure crystalline flute resonance: clean fundamental + faint airy 2nd harmonic + gentle bamboo bore.
                    v.phases[0] += 2 * pi * pitch * invSr;
                    if (v.phases[0] > 2 * pi)
                        v.phases[0] -= 2 * pi;
                    float pureHarm = (std::sin(v.phases[0]) * .78f + std::sin(2.f * v.phases[0]) * .13f) * toneLevel;
                    float hollowWind = (bpCav * .20f + bpAir * .09f) * breathWeight * (1.f - .68f * toneLevel);
                    float cleanTone = refl * .30f * toneLevel + pureHarm * .48f;
                    sig = hollowWind + cleanTone;
                } else {
                    // Morph smoothly between hollow resonant bamboo wind and singing waveguide tone.
                    float hollowWind = (bpCav * .42f + bpAir * .24f) * breathWeight * (1.f - .45f * toneLevel);
                    float woodyTone = refl * .68f * toneLevel;
                    sig = hollowWind + woodyTone;
                }
                float bodyCutoff = g ? (1650.f + 1850.f * toneLevel + 360.f * bendBrightness)
                                     : (1050.f + 950.f * toneLevel + 320.f * bendBrightness);
                float lpOut, bpOut, hpOut;
                v.filterC.step(sig, bodyCutoff, .72f, sr, lpOut, bpOut, hpOut);
                sample = lpOut * v.gain;
                wetSend = g ? .95f : .93f;
                break;
            }
            case SoundCue::WaterBedPreview:
                break;
            }

            // Manual previews remain audible immediately even during the gentle startup fade-in.
            float voiceFade = v.preview ? 1.f : startupGain;
            sample *= voiceFade;

            // Equal-power stereo panning.
            float angle = (v.pan + 1.f) * .25f * pi;
            float pL = std::cos(angle), pR = std::sin(angle);
            dryL += sample * pL * (1.f - wetSend * .62f);
            dryR += sample * pR * (1.f - wetSend * .62f);
            revInL += sample * pL * wetSend;
            revInR += sample * pR * wetSend;
        }

        float wetL, wetR;
        float revDamp = mix(.32f, .58f, smoothGlacial);
        float revFb = mix(.855f, .885f, smoothGlacial);
        float revMod = mix(5.5f, 3.6f, smoothGlacial);
        reverb.process(revInL, revInR, wetL, wetR, sr, revDamp, revFb, revMod);
        float wetMix = mix(.88f, .94f, smoothGlacial);
        float mixL = dryL + wetL * wetMix;
        float mixR = dryR + wetR * wetMix;
        // Master DC blocker keeps long meditative reverb tails centered cleanly at zero.
        float cleanL = mixL - dcInL + .997f * dcOutL;
        dcInL = mixL;
        dcOutL = cleanL;
        float cleanR = mixR - dcInR + .997f * dcOutR;
        dcInR = mixR;
        dcOutR = cleanR;
        interleavedStereo[i * 2] = std::tanh(cleanL * smoothGain * 1.55f);
        interleavedStereo[i * 2 + 1] = std::tanh(cleanR * smoothGain * 1.55f);
    }
}
bool writeWavStereo(const std::string &path, const float *interleavedStereo, size_t frames, int sampleRate) {
    if (!interleavedStereo || frames == 0 || sampleRate <= 0)
        return false;
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out)
        return false;
    uint32_t dataBytes = uint32_t(frames * 2 * sizeof(int16_t));
    uint32_t riffSize = 36 + dataBytes;
    uint16_t fmt = 1, channels = 2, blockAlign = 4, bits = 16;
    uint32_t fmtSize = 16, sr32 = uint32_t(sampleRate), byteRate = sr32 * blockAlign;
    auto put32 = [&](uint32_t v) { out.write(reinterpret_cast<const char *>(&v), 4); };
    auto put16 = [&](uint16_t v) { out.write(reinterpret_cast<const char *>(&v), 2); };
    out.write("RIFF", 4);
    put32(riffSize);
    out.write("WAVEfmt ", 8);
    put32(fmtSize);
    put16(fmt);
    put16(channels);
    put32(sr32);
    put32(byteRate);
    put16(blockAlign);
    put16(bits);
    out.write("data", 4);
    put32(dataBytes);
    for (size_t i = 0; i < frames * 2; i++) {
        float s = clamp(interleavedStereo[i], -1.f, 1.f);
        int16_t pcm = int16_t(std::lround(s * 32767.f));
        out.write(reinterpret_cast<const char *>(&pcm), 2);
    }
    return out.good();
}
} // namespace tank
