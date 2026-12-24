#include "audio.hpp"
#include "sakura.hpp"
#include "synth.hpp"
#include "simulation.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
namespace tank {
static constexpr std::array<float, 6> deepScaleHz = {146.83f, 164.81f, 174.61f, 220.00f, 233.08f, 293.66f}; // D Hirajoshi
static constexpr std::array<float, 8> shakuScaleHz = {220.00f, 233.08f, 293.66f, 329.63f,
                                                      349.23f, 440.00f, 466.16f, 587.33f}; // A3..D5 D Hirajoshi
static constexpr std::array<float, 8> dPentatonicHz = {293.66f, 329.63f, 369.99f, 440.00f,
                                                      493.88f, 587.33f, 659.25f, 739.99f};

// A short impact and three glass modes. The relative pitches and damping
// change with the material suggested by the surrounding water.
struct TapTone {
    float pitch, spread, impactHz, impactGain, second, third, brightness, decay, wet;
};
static constexpr TapTone tapTones[] = {
    {1180, 300, 120, .32f, 2.756f, 5.404f, 1.f,   2.1f, .88f}, // Deep
    {1460, 400, 162, .14f, 2.756f, 5.404f, 1.12f, 1.7f, .92f}, // Vault
    { 430, 110, 104, .47f, 1.437f, 3.13f,   .81f, 4.2f, .77f}, // Spires
    { 670, 150, 145, .34f, 2.08f,  3.74f,   .68f, 3.7f, .99f}, // Lair
    {1040, 280, 220, .15f, 1.503f, 3.02f,   .97f, 4.5f, .65f}, // Reef
    { 570, 100, 184, .45f, 1.68f,  3.83f,   .53f, 8.8f, .61f}, // Kelp
    { 268,  62,  91, .53f, 2.36f,  3.91f,   .42f, 3.1f, .91f}, // Fall
    { 392,  76, 132, .46f, 1.73f,  2.87f,   .39f, 6.7f, .65f}, // Roots
    {1280, 270, 168, .21f, 2.04f,  4.15f,   .94f, 2.8f, .82f}, // Tide
    { 940, 210, 147, .24f, 1.998f, 3.01f,   .86f, 2.6f, .86f}, // Voyage
    { 440,  95, 118, .48f, 2.18f,  3.82f,   .64f, 2.5f, .84f}, // Shipwreck
};
struct FeedTone {
    float pitch, spread, seconds, endRatio, bloomPitch, bloomDecay, wet, gain;
};
static constexpr FeedTone feedTones[] = {
    {380, 100, .14f, 2.45f, 2.f,  2.4f, .85f, .24f}, // Deep
    {490, 130, .14f, 2.45f, 1.5f, 2.4f, .85f, .22f}, // Vault
    {216,  48, .10f, 1.64f, 1.f,  3.8f, .73f, .36f}, // Spires
    {315,  76, .15f, 1.86f, 1.5f, 3.1f, .98f, .29f}, // Lair
    {508,  94, .10f, 1.72f, 1.f,  4.5f, .63f, .24f}, // Reef
    {294,  64, .17f, 1.36f, 1.5f, 3.8f, .66f, .24f}, // Kelp
    {246,  50, .23f,  .57f,  .8f, 1.9f, .93f, .26f}, // Fall
    {256,  58, .16f, 1.48f, 1.3f, 4.4f, .58f, .27f}, // Roots
    {445, 110, .15f, 2.03f, 1.5f, 2.8f, .78f, .24f}, // Tide
    {370,  92, .16f, 1.88f, 1.5f, 2.5f, .84f, .24f}, // Voyage
    {295,  68, .18f, 1.55f, 1.2f, 2.2f, .82f, .28f}, // Shipwreck
};
static_assert(std::size(tapTones) == soundClassCatalog[0].weights.size());
static_assert(std::size(feedTones) == std::size(tapTones));

// Uniformly choose from a five-note register, skipping the previous pitch when it falls inside.
static int choosePitch(float random01, int first, int &last) {
    bool skip = last >= first && last < first + 5;
    int pitch = first + int(random01 * (skip ? 4 : 5));
    if (skip && pitch >= last)
        ++pitch;
    last = pitch;
    return pitch;
}
static float smoothstep01(float t) {
    t = clamp(t);
    return t * t * (3.f - 2.f * t);
}
// Quintic C2-continuous S-curve: zero slope AND zero curvature at 0 and 1 for imperceptible fade boundaries.
static float smootherstep01(float t) {
    t = clamp(t);
    return t * t * t * (t * (t * 6.f - 15.f) + 10.f);
}
void SoundscapeEngine::Svf::setParams(float cutoffHz, float q, float sampleRate) {
    float g = std::tan(pi * std::clamp(cutoffHz / sampleRate, .0002f, .42f));
    k = 1.f / std::max(.1f, q);
    a1 = 1.f / (1.f + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
    cachedCutoff = cutoffHz;
    cachedQ = q;
    cachedSr = sampleRate;
}
void SoundscapeEngine::Svf::stepPrepared(float v0, float &lp, float &bp, float &hp) {
    float v3 = v0 - ic2eq;
    float v1 = a1 * ic1eq + a2 * v3;
    float v2 = ic2eq + a2 * ic1eq + a3 * v3;
    ic1eq = flushDenormal(2.f * v1 - ic1eq);
    ic2eq = flushDenormal(2.f * v2 - ic2eq);
    lp = v2;
    bp = v1;
    hp = v0 - k * v1 - v2;
}
void SoundscapeEngine::Svf::step(float v0, float cutoffHz, float q, float sampleRate, float &lp, float &bp,
                                 float &hp) {
    if (cutoffHz != cachedCutoff || q != cachedQ || sampleRate != cachedSr)
        setParams(cutoffHz, q, sampleRate);
    stepPrepared(v0, lp, bp, hp);
}
void SoundscapeEngine::Svf::stepControl(float v0, float cutoffHz, float q, float sampleRate, bool update,
                                        float &lp, float &bp, float &hp) {
    if (update || cachedSr <= 0.f)
        setParams(cutoffHz, q, sampleRate);
    stepPrepared(v0, lp, bp, hp);
}
float SoundscapeEngine::Allpass::step(float x, float g) {
    float delayed = buf[idx];
    float y = -g * x + delayed;
    buf[idx] = flushDenormal(x + g * y);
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
        modVal[i] = std::sin(lfoPhase[i]);
        modStep[i] = 0.f;
    }
    modTick = 0;
}
void SoundscapeEngine::UnderwaterReverb::process(float inL, float inR, float &outL, float &outR,
                                                 float sampleRate, float damp, float fb, float modDepth, float cavern) {
    float dL = apL2.step(apL1.step(inL, .52f), .48f);
    float dR = apR2.step(apR1.step(inR, .52f), .48f);
    constexpr std::array<float, 4> lfoRates = {.17f, .21f, .27f, .33f};
    std::array<float, 4> tap{};
    constexpr size_t mask = 8191;
    damp = clamp(damp, .12f, .85f);
    fb = clamp(fb, .4f, .91f);
    if (modTick == 0) {
        const float stepScale = (2.f * pi * float(controlStride)) / sampleRate;
        for (size_t i = 0; i < 4; i++) {
            lfoPhase[i] += stepScale * lfoRates[i];
            if (lfoPhase[i] > 2.f * pi)
                lfoPhase[i] -= 2.f * pi;
            float target = std::sin(lfoPhase[i]);
            modStep[i] = (target - modVal[i]) * (1.f / float(controlStride));
        }
    }
    if (++modTick == controlStride)
        modTick = 0;
    for (size_t i = 0; i < 4; i++) {
        modVal[i] += modStep[i];
        float mod = modDepth * modVal[i];
        float delayF = float(baseDelay[i]) + mod;
        size_t dInt = size_t(delayF);
        float frac = delayF - float(dInt);
        size_t r0 = (writeIdx[i] - dInt) & mask;
        size_t r1 = (r0 - 1) & mask;
        float sample = lines[i][r0] * (1.f - frac) + lines[i][r1] * frac;
        // High-frequency absorption inside the reverb loop (dark in abyssal water, crisp under polar ice).
        dampState[i] = flushDenormal(dampState[i] + (sample - dampState[i]) * damp);
        tap[i] = dampState[i];
    }
    // Two early, asymmetric stone reflections, taken before the diffuse tail.
    float stoneL = lines[1][(writeIdx[1] - baseDelay[1] / 2) & mask];
    float stoneR = lines[2][(writeIdx[2] - baseDelay[2] * 3 / 4) & mask];
    // Orthogonal 4x4 Hadamard mixing matrix (energy-preserving, lush non-metallic tail).
    float h0 = .5f * (tap[0] + tap[1] + tap[2] + tap[3]);
    float h1 = .5f * (tap[0] - tap[1] + tap[2] - tap[3]);
    float h2 = .5f * (tap[0] + tap[1] - tap[2] - tap[3]);
    float h3 = .5f * (tap[0] - tap[1] - tap[2] + tap[3]);
    lines[0][writeIdx[0]] = flushDenormal(dL * .55f + h0 * fb);
    lines[1][writeIdx[1]] = flushDenormal(dR * .55f + h1 * fb);
    lines[2][writeIdx[2]] = flushDenormal(dL * .45f + h2 * fb);
    lines[3][writeIdx[3]] = flushDenormal(dR * .45f + h3 * fb);
    for (size_t i = 0; i < 4; i++)
        writeIdx[i] = (writeIdx[i] + 1) & mask;
    outL = .55f * (tap[0] + tap[2]) + cavern * .34f * stoneL;
    outR = .55f * (tap[1] + tap[3]) + cavern * .31f * stoneR;
}
SoundscapeEngine::SoundscapeEngine(float sampleRate, uint32_t seed)
    : sr(std::max(16000.f, sampleRate)), rng(seed ? seed * 747796405u + 2891336453u : 0x9e3779b9u) {
    synth = std::make_unique<Synthesizer>(sr);
    sakura = std::make_unique<Sakura>(sr);
    setScoreSeed(seed);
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
SoundscapeEngine::~SoundscapeEngine() = default;
void SoundscapeEngine::setScoreSeed(uint32_t seed) {
    scoreSeed.store(seed, std::memory_order_relaxed);
}
void SoundscapeEngine::setMix(SoundTheme theme, uint32_t mask) {
    auto flag = uint32_t(theme) << themeShift;
    enabledClasses.store(flag | (mask & allSounds(theme)), std::memory_order_relaxed);
}
void SoundscapeEngine::setClassMask(uint32_t mask) {
    setMix(SoundTheme::Acoustic, mask);
}
void SoundscapeEngine::setStartupFadeSeconds(float seconds) {
    startupFadeSec.store(std::max(0.f, seconds), std::memory_order_relaxed);
}
void SoundscapeEngine::setEnvironment(float currentStrength, float calmness, int biome, V2 schoolRush) {
    rushLeft.store(clamp(schoolRush.x), std::memory_order_relaxed);
    rushRight.store(clamp(schoolRush.y), std::memory_order_relaxed);
    envCurrent.store(clamp(currentStrength, 0.f, 2.5f), std::memory_order_relaxed);
    envCalmness.store(clamp(calmness), std::memory_order_relaxed);
    envBiome.store(std::clamp(biome, 0, int(room.size())), std::memory_order_relaxed);
}
void SoundscapeEngine::trigger(SoundCue cue, float pan, float intensity, float size, bool preview) {
    enqueue({cue, clamp(pan, -1.f, 1.f), clamp(intensity, .05f, 1.5f), clamp(size, .4f, 2.f), preview});
}
void SoundscapeEngine::previewPatch(SynthPatch patch) {
    if (size_t(patch) < synthCatalog.size())
        enqueue({SoundCue::GlassTap, 0.f, 1.f, 1.f, true, patch});
}
void SoundscapeEngine::previewSakura(SakuraVoice voice) {
    if (size_t(voice) < sakuraCatalog.size())
        enqueue({SoundCue::GlassTap, 0.f, 1.f, 1.f, true, SynthPatch::Count, voice});
}
void SoundscapeEngine::enqueue(SoundEvent event) {
    size_t head = qHead.load(std::memory_order_relaxed);
    size_t next = (head + 1) % queueSize;
    if (next == qTail.load(std::memory_order_acquire))
        return; // Drop gracefully if bursty; never block main thread.
    queue[head] = event;
    qHead.store(next, std::memory_order_release);
}
void SoundscapeEngine::previewClass(SoundClass cls) {
    if (size_t(cls) < soundClassCatalog.size())
        trigger(soundClassCatalog[size_t(cls)].cue, 0.f, 1.f, 1.f, true);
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
void SoundscapeEngine::drainQueue(uint32_t mask) {
    size_t tail = qTail.load(std::memory_order_relaxed);
    while (tail != qHead.load(std::memory_order_acquire)) {
        SoundEvent ev = queue[tail];
        tail = (tail + 1) % queueSize;
        qTail.store(tail, std::memory_order_release);
        if (selected == SoundTheme::Synthesizer) {
            if (!ev.preview || ev.patch != SynthPatch::Count)
                synth->trigger(ev, mask);
            continue;
        }
        if (selected == SoundTheme::Sakura) {
            if (!ev.preview || ev.sakuraVoice != SakuraVoice::Count)
                sakura->trigger(ev, mask);
            continue;
        }
        if (ev.patch != SynthPatch::Count || ev.sakuraVoice != SakuraVoice::Count)
            continue;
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
            bool isSwell = soundClassCatalog[size_t(soundClassForCue(v.cue))].swellColumn;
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
    slot->biome = activeBiome;
    slot->cue = ev.cue;
    slot->classBit = soundClassBit(soundClassForCue(ev.cue));
    slot->pan = clamp(ev.pan, -.85f, .85f);
    bool glacial = slot->biome == 1;
    float r0 = nextRandom() * .5f + .5f;
    float r1 = nextRandom() * .5f + .5f;
    switch (ev.cue) {
    case SoundCue::GlassTap: {
        const auto &tap = tapTones[slot->biome];
        slot->duration = 5.f / tap.decay;
        slot->gain = (glacial ? .17f : .18f) * ev.intensity;
        slot->freq = tap.pitch + r0 * tap.spread;
        slot->paramA = tap.impactHz * (.9f + .2f * r1);
        break;
    }
    case SoundCue::FeedDrop: {
        const auto &drop = feedTones[slot->biome];
        slot->duration = 4.f / drop.bloomDecay;
        slot->gain = drop.gain * ev.intensity;
        slot->freq = drop.pitch + r0 * drop.spread;
        auto note = [r1](const auto &scale) {
            return scale[std::min(size_t(r1 * scale.size()), scale.size() - 1)];
        };
        float pitch = slot->biome == silverTide                                      ? note(tideScaleHz)
                      : (glacial || slot->biome == 4 || slot->biome == openVoyage) ? note(dPentatonicHz)
                                                                                   : note(deepScaleHz);
        slot->paramA = pitch * drop.bloomPitch;
        slot->paramB = std::log(drop.endRatio) / drop.seconds;
        slot->paramC = .88f + .24f * r1; // Small changes in the spacing of the replies.
        break;
    }
    case SoundCue::MedusaGong: {
        // Larger medusae resonate deeper; Subglacial Vault uses a crystalline singing-bowl harmonic bloom.
        slot->duration = glacial ? 7.4f : 6.8f;
        slot->gain = (glacial ? .145f : .16f) * ev.intensity;
        float pitchScale = 1.f / std::sqrt(std::max(.5f, ev.size));
        if (glacial) {
            size_t noteIdx = size_t(r0 * 5) % 5;
            slot->freq = dPentatonicHz[noteIdx] * .58f * pitchScale;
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
    case SoundCue::BoneResonance:
        slot->duration = 8.f + 3.f * r0;
        slot->gain = .117f * ev.intensity;
        slot->freq = 61.f + 24.f * r1;
        slot->paramA = 1.74f + .09f * nextRandom();
        slot->paramB = .44f + .07f * nextRandom();
        slot->colour = 3.12f + .21f * nextRandom();
        break;
    case SoundCue::DeepDrone:
        slot->duration = ev.preview ? 11.f : (24.f + r0 * 8.f);
        slot->gain = (glacial ? .15f : .20f) * ev.intensity;
        slot->freq = glacial ? (r1 > .5f ? 146.83f : 110.0f) : (r1 > .5f ? 73.42f : 55.0f);
        slot->paramA = 1.498f;                                      // Pure fifth upper voice
        slot->paramB = glacial ? 2.0f : (r0 > .5f ? 1.189f : 2.f); // Airy octave under ice vs dark minor 3rd
        break;
    case SoundCue::WhaleCall:
        prepareWhale(*slot, ev.intensity);
        break;
    case SoundCue::Trautonium:
        slot->freq = deepScaleHz[int(r1 * 4)] * (activeBiome == 2 ? .72f : 1.f);
        slot->duration = ev.preview ? 9.f : 14.f + 8.f * r0;
        slot->gain = .134f * ev.intensity;
        slot->style = nextRandom() > 0;
        slot->paramA = nextRandom() * .21f;
        slot->paramB = r0 * 2 * pi;
        break;
    case SoundCue::TrumpetMarine:
        slot->freq = r1 < .5f ? 55.f : 73.42f;
        slot->duration = ev.preview ? 8.f : 10.f + 7.f * r0;
        slot->gain = .128f * ev.intensity;
        slot->paramA = nextRandom() > 0.f ? 3.f : 4.f;
        slot->paramB = slot->paramA + (nextRandom() > 0.f ? 1.f : -1.f);
        slot->colour = .5f * (nextRandom() + drift);
        break;
    case SoundCue::GlassChoir:
        prepareGlassArmonica(*slot, ev.intensity, ev.preview);
        break;
    case SoundCue::ContrabassFlute:
        prepareContrabassFlute(*slot, ev.intensity, ev.preview);
        break;
    case SoundCue::Handpan:
        prepareHandpan(*slot, ev.intensity, ev.preview);
        break;
    case SoundCue::SilkHarmonics:
        prepareSilkHarmonics(*slot, ev.intensity);
        break;
    case SoundCue::WindChimes:
        prepareWindChimes(*slot, ev.intensity);
        break;
    case SoundCue::CanopyRain:
    case SoundCue::CanopyWind:
        slot->duration = ev.preview ? 5.f : 9.f + 9.f * r0;
        slot->freq = ev.cue == SoundCue::CanopyRain ? 420.f + 120.f * r1 : 138.f + 78.f * r1;
        slot->gain = .26f * ev.intensity;
        slot->paramA = pi * nextRandom();
        slot->paramC = .27f * nextRandom();
        break;
    case SoundCue::DistantBirds:
    case SoundCue::LeafDrops: {
        bool birds = ev.cue == SoundCue::DistantBirds;
        slot->gain = (birds ? .050f : .105f) * ev.intensity;
        slot->strikeCount = 2 + int(3.f * r0);
        float at = .02f;
        float root = birds ? 530.f + 180.f * r1 : 225.f + 130.f * r1;
        for (int i = 0; i < slot->strikeCount; ++i) {
            slot->strikes[i] = {at, root * (1.f + .19f * nextRandom()), .73f + .22f * nextRandom()};
            at += birds ? .41f + .12f * nextRandom() : .59f + .49f * nextRandom();
        }
        slot->duration = at + .43f;
        break;
    }
    case SoundCue::FrondBrush:
        slot->duration = ev.preview ? 6.f : 8.5f + 4.f * r0;
        slot->freq = 185.f + 115.f * r1;
        slot->gain = .225f * ev.intensity;
        slot->paramA = 13.f + 6.f * nextRandom();
        slot->paramB = pi * nextRandom();
        slot->paramC = nextRandom() < 0 ? -.36f : .36f;
        break;
    case SoundCue::KelpFloats: {
        // A loose cluster of buoyant bulbs touches, separates and rebounds.
        float root = 138.f + 111.f * r0;
        float gap = .21f + .31f * r1;
        slot->gain = .155f * ev.intensity;
        slot->paramC = .46f * nextRandom();
        slot->strikeCount = 2 + int(1.5f * (1.f + nextRandom()));
        float at = 0.f;
        for (int i = 0; i < slot->strikeCount; ++i) {
            slot->strikes[i] = {at, root * (1.f + .18f * nextRandom()), .96f - .18f * i};
            at += gap * (.92f + .42f * nextRandom());
        }
        slot->duration = at + .52f;
        break;
    }
    case SoundCue::MarimbaRipple:
    case SoundCue::TideChimes:
        prepareRipple(*slot, ev.intensity);
        break;
    case SoundCue::IceFracture:
        slot->freq = 870.f + 690.f * r0;
        slot->duration = 1.8f + 1.3f * r1;
        slot->gain = .068f * ev.intensity;
        break;
    case SoundCue::ReefCrackle:
    case SoundCue::VentBubbles:
    case SoundCue::CaveDrops: {
        bool snap = ev.cue == SoundCue::ReefCrackle;
        bool gas = ev.cue == SoundCue::VentBubbles;
        slot->freq = snap ? 1680.f + 1330.f * r0 : gas ? 145.f + 160.f * r0 : 470.f + 380.f * r0;
        slot->gain = .14f * ev.intensity;
        slot->clicksLeft = snap ? 4 + int(9 * r1) : gas ? 3 + int(4 * r1) : 1 + int(3 * r1);
        slot->clickInterval = snap ? .15f : gas ? .35f : .94f;
        slot->duration = slot->clicksLeft * slot->clickInterval * 1.45f + .35f;
        break;
    }
    case SoundCue::IceResonance:
        slot->duration = glacial ? (7.2f + r0 * 2.8f) : (6.5f + r0 * 2.6f);
        slot->gain = (glacial ? .135f : .13f) * ev.intensity;
        slot->freq = glacial ? (620.f + r0 * 300.f) : (490.f + r0 * 210.f);
        slot->paramA = glacial ? (190.f + r1 * 95.f) : (115.f + r1 * 55.f);
        slot->paramB = glacial ? (r1 > .5f ? 1.5f : 2.0f) : (1.48f + r1 * .24f);
        slot->colour = std::log(slot->paramA / slot->freq);
        slot->paramC = slot->freq;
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
        if (slot->biome == silverTide || slot->biome == openVoyage) {
            slot->gain = .24f * ev.intensity;
            prepareTideFlute(*slot, style, r2);
        } else if (glacial) {
            if (style == 0) {
                size_t i0 = 1 + size_t(r1 * 5) % 5; // E4..D5 luminous airy register
                float f0 = dPentatonicHz[i0];
                float dur = 6.0f + r2 * 2.0f;
                slot->segmentCount = 1;
                slot->segments[0] = {0.f, dur, f0, f0 * (1.008f + .006f * r2), .94f, .44f, 0.f};
                slot->duration = dur + .4f;
                slot->freq = f0;
            } else if (style == 1) {
                size_t i0 = size_t(r1 * 5) % 5;
                size_t i1 = std::min(dPentatonicHz.size() - 1, i0 + (r2 > .45f ? size_t(2) : size_t(1)));
                float f0 = dPentatonicHz[i0], f1 = dPentatonicHz[i1];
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
                float f0 = dPentatonicHz[i0], f1 = dPentatonicHz[i1];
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
                float f0 = dPentatonicHz[i0], f1 = dPentatonicHz[i1];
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
    // Very slow changes in touch connect successive gestures across several minutes.
    if (!ev.preview)
        slot->gain *= 1.f + .075f * drift;
}

void SoundscapeEngine::prepareRipple(Voice &v, float intensity) {
    bool chimes = v.cue == SoundCue::TideChimes;
    v.gain = intensity * (chimes ? .084f : .146f);
    v.paramC = nextRandom() < 0 ? -.56f : .56f;
    float pulse = .235f + .037f * nextRandom() - .014f * drift;
    auto pick = [&](int count) { return int(.5f * (1 + nextRandom()) * count); };
    float time = 0;
    auto strike = [&](float hz, float strength) {
        v.strikes[v.strikeCount++] = {time, hz, strength * (1.f + .08f * nextRandom())};
    };
    if (chimes) {
        // A small arc of drops, gradually drawing together and getting quieter.
        int count = 4 + pick(3);
        int root = choosePitch(.5f * (1 + nextRandom()), 0, lastChimeRoot);
        bool rising = nextRandom() > 0;
        for (int i = 0; i < count; ++i) {
            int step = i < 4 ? i : 6 - i;
            strike(2.f * dPentatonicHz[root + (rising ? step : 3 - step)], .94f - .12f * i);
            time += pulse * (.92f - .095f * i);
        }
    } else {
        // Repeat a short rhythmic cell with a softer answer, changing the
        // voicing and landing note without losing the pulse between hands.
        constexpr int shapes[][5] = {{0, 2, 3, 1, 4}, {3, 1, 0, 2, 1}, {0, 3, 2, 4, 3}, {2, 0, 3, 2, 1}};
        constexpr int beats[][5] = {{0, 1, 2, 4, 5}, {0, 2, 3, 4, 6}, {0, 1, 3, 5, 6}};
        const auto &shape = shapes[pick(std::size(shapes))];
        const auto &rhythm = beats[pick(std::size(beats))];
        int root = choosePitch(.5f * (1 + nextRandom()), 1, lastMarimbaRoot);
        int count = 3 + pick(3);
        int shift = nextRandom() < 0 ? -1 : 1;
        float swing = .08f + .06f * nextRandom();
        for (int answer = 0; answer < 2; ++answer) {
            for (int i = 0; i < count; ++i) {
                int beat = 8 * answer + rhythm[i];
                time = pulse * (beat + (beat % 2 ? swing : 0.f)) + (beat ? .009f * nextRandom() : 0.f);
                int degree = root + shape[i] + shift * answer;
                if (answer && i == count - 1)
                    degree = root;
                float hz = dPentatonicHz[degree % 5] * (degree < 5 ? .5f : degree < 10 ? 1.f : 2.f);
                float accent = i == 0 ? 1.f : beat % 2 ? .56f : .78f;
                strike(hz, accent * (answer ? .78f : 1.f));
            }
        }
    }
    v.duration = v.strikes[v.strikeCount - 1].start + 1.35f;
}

void SoundscapeEngine::changeBiome(int biome) {
    if (activeBiome == biome)
        return;
    fromRoom = room;
    morphFrame = 0;
    if (activeBiome < 0) {
        smoothBedGain = (acousticMask & soundClassBit(SoundClass::WaterBed)) ? 1.f : 0.f;
        if (biome != 0)
            room[biome - 1] = 1.f;
        morphFrame = uint32_t(sr * 8);
        snippetTimer = biome == 4 ? 5.f : biome == 2 ? 8.f : biome == 7 ? 6.f : 17.f;
    } else {
        // Let the previous setting recede before starting new autonomous gestures.
        snippetTimer = clamp(snippetTimer, 5.f, 12.f);
        swellTimer = clamp(swellTimer, 7.f, 16.f);
    }
    if (biome == silverTide || biome == openVoyage) {
        swellTimer = biome == openVoyage ? 6.5f : 6.f;
        lastSwellKind = -1;
    }
    activeBiome = biome;
}

void SoundscapeEngine::updateDirector(float dt, uint32_t mask) {
    gongCooldown = std::max(0.f, gongCooldown - dt);
    driftAge += dt;
    if (driftAge >= driftDuration) {
        driftStart = driftTarget;
        driftTarget = nextRandom();
        driftDuration = 108.f + 72.f * nextRandom();
        driftAge = 0.f;
    }
    drift = mix(driftStart, driftTarget, smootherstep01(driftAge / driftDuration));
    swellTimer -= dt;
    snippetTimer -= dt;
    if (swellTimer > 0 && snippetTimer > 0)
        return;

    auto choose = [&](bool swell, int &last) {
        float sum = 0.f;
        int choices = 0;
        std::array<float, soundClassCount> weight{};
        for (const auto &sc : soundClassCatalog) {
            if (sc.swellColumn != swell || !(mask & soundClassBit(sc.id)) ||
                sc.id == SoundClass::WaterBed || sc.id == SoundClass::MedusaGong ||
                sc.id == SoundClass::FeedDrop || sc.id == SoundClass::GlassTap)
                continue;
            // A manually enabled guest instrument always gets a chance.
            float w = float(sc.weights[activeBiome]);
            if (w == 0)
                w = 8.f;
            if (sc.id == SoundClass::Shakuhachi)
                w *= .45f + .55f * smoothCalm;
            ++choices;
            weight[size_t(sc.id)] = w;
            sum += w;
        }
        if (sum == 0)
            return false;
        // Give the opening to the glass bowls when enabled. The flute
        // answers less often, leaving long gaps for the water alone.
        if (activeBiome == silverTide && swell && last < 0 && weight[size_t(SoundClass::GlassChoir)] > 0) {
            last = int(SoundClass::GlassChoir);
            spawnVoice({SoundCue::GlassChoir, 0.f, .82f, 1.f, false});
            return true;
        }
        if (activeBiome == openVoyage && swell && last < 0 && weight[size_t(SoundClass::ContrabassFlute)] > 0) {
            last = int(SoundClass::ContrabassFlute);
            spawnVoice({SoundCue::ContrabassFlute, nextRandom() * .34f, .78f, 1.f, false});
            return true;
        }
        if (last >= 0 && choices > 1) {
            // With two choices, a ban on repeats would produce a predictable alternation.
            float penalty = choices == 2 ? .55f : 1.f;
            sum -= weight[last] * penalty;
            weight[last] *= 1.f - penalty;
        }
        float pick = (nextRandom() * .5f + .5f) * sum;
        for (const auto &sc : soundClassCatalog) {
            float w = weight[size_t(sc.id)];
            if (w == 0.f)
                continue;
            pick -= w;
            if (pick > 0.f)
                continue;
            last = int(sc.id);
            float pan = nextRandom() * (swell ? .50f : .75f);
            float intensity = .86f + .14f * nextRandom();
            spawnVoice({sc.cue, pan, intensity, 1.f, false});
            return true;
        }
        return false;
    };

    // An autonomous swell gets the whole space. Interactions and auditions stay responsive.
    if (swellTimer <= 0) {
        bool busy = std::any_of(voices.begin(), voices.end(), [](const Voice &v) {
            return v.active && soundClassCatalog[size_t(soundClassForCue(v.cue))].swellColumn;
        });
        if (!busy && choose(true, lastSwellKind)) {
            float interval = activeBiome == 4            ? 20.f + 6.f * nextRandom()
                             : activeBiome == silverTide ? 23.f + 5.f * nextRandom()
                             : activeBiome == openVoyage ? 34.f + 10.f * nextRandom()
                                                         : 33.f + 10.f * nextRandom();
            swellTimer = interval + 3.f * drift + (activeBiome == 6 ? 12.f : 0.f);
            // Leave room for the answering figure before another cluster can enter.
            snippetTimer = std::max(snippetTimer, lastSwellKind == int(SoundClass::MarimbaRipple) ? 7.f : 4.f);
        } else {
            swellTimer = 4.f;
        }
    }
    if (snippetTimer <= 0) {
        constexpr float spacing[] = {49.f, 33.f, 22.f, 26.f, 11.f, 27.f, 61.f, 19.f, 25.f, 38.f, 34.f};
        static_assert(std::size(spacing) == soundClassCatalog[0].weights.size());
        if (choose(false, lastSnippetKind)) {
            snippetTimer = spacing[activeBiome] * (1.f + .38f * nextRandom() + .12f * drift);
            swellTimer = std::max(swellTimer, 3.f);
        } else {
            snippetTimer = 5.f;
        }
    }
}
// Snapshot all audible levels, including an interrupted crossfade. They
// continue to sum to one even when switching themes quickly.
void SoundscapeEngine::ThemeFade::start(SoundTheme theme, bool immediate) {
    if (immediate)
        levels[size_t(theme)] = 1.f;
    from = levels;
    elapsed = immediate ? UINT32_MAX : 0;
}
void SoundscapeEngine::ThemeFade::advance(SoundTheme theme, uint32_t duration) {
    if (elapsed >= duration)
        return;
    float t = smoothstep01(float(++elapsed) / duration);
    for (size_t j = 0; j < levels.size(); ++j)
        levels[j] = mix(from[j], j == size_t(theme) ? 1.f : 0.f, t);
}
void SoundscapeEngine::render(float *interleavedStereo, size_t frames) {
    if (!interleavedStereo || frames == 0)
        return;
    ScopedFlushDenormals flushDenormals;
    int biome = envBiome.load(std::memory_order_relaxed);
    uint32_t selection = enabledClasses.load(std::memory_order_relaxed);
    auto theme = selection == automaticMask ? SoundTheme::Acoustic : SoundTheme(selection >> themeShift);
    uint32_t switches = selection == automaticMask ? defaultSoundMask(biome) : selection & maskBits;
    bool synthSelected = theme == SoundTheme::Synthesizer;
    bool sakuraSelected = theme == SoundTheme::Sakura;
    if (synthSelected)
        synth->select(biome, scoreSeed.load(std::memory_order_relaxed), switches);
    else if (sakuraSelected)
        sakura->select(biome, scoreSeed.load(std::memory_order_relaxed), switches);
    else
        acousticMask = switches;
    if (activeBiome < 0 || theme != selected) {
        selected = theme;
        musicFade.start(theme, activeBiome < 0);
        eventFade.start(theme, activeBiome < 0);
    }
    changeBiome(biome);
    drainQueue(switches);
    bool runAudio = enabled.load(std::memory_order_relaxed) && !paused.load(std::memory_order_relaxed);
    float desiredGain = runAudio ? targetVolume.load(std::memory_order_relaxed) : 0.f;
    float targetCur = envCurrent.load(std::memory_order_relaxed);
    float targetCalm = envCalmness.load(std::memory_order_relaxed);
    V2 targetRush{rushLeft.load(std::memory_order_relaxed), rushRight.load(std::memory_order_relaxed)};
    uint32_t mask = acousticMask;
    bool bedEnabled = (mask & soundClassBit(SoundClass::WaterBed)) != 0;
    float fadeDur = startupFadeSec.load(std::memory_order_relaxed);
    float gainCoeff = 1.f - std::exp(-1.f / (sr * .06f));
    float bedCoeff = 1.f - std::exp(-1.f / (sr * .35f));
    float envCoeff = 1.f - std::exp(-1.f / (sr * .4f));
    const uint32_t morphLength = uint32_t(sr * 8);
    float invSr = 1.f / sr;

    for (size_t i = 0; i < frames; i++) {
        smoothGain = flushDenormal(smoothGain + (desiredGain - smoothGain) * gainCoeff);
        smoothCurrent += (targetCur - smoothCurrent) * envCoeff;
        smoothCalm += (targetCalm - smoothCalm) * envCoeff;
        if (runAudio && theme == SoundTheme::Acoustic && ++directorFrames == 128) {
            updateDirector(128.f * invSr, mask);
            directorFrames = 0;
        }
        if (runAudio && morphFrame < morphLength) {
            float blend = smootherstep01(float(++morphFrame) / morphLength);
            for (size_t j = 0; j < room.size(); ++j)
                room[j] = mix(fromRoom[j], activeBiome == int(j + 1) ? 1.f : 0.f, blend);
        }
        const auto &[ice, vents, cave, reef, kelp, fall, roots, shoal, voyageBed, wreckBed] = room;
        float rushScale = shoal + .88f * voyageBed + .72f * wreckBed;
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
        smoothBedGain = flushDenormal(smoothBedGain + (desiredBed - smoothBedGain) * bedCoeff);
        // A short independent ramp lets taps and previews answer immediately.
        bool synthAudible = synthSelected || musicFade[SoundTheme::Synthesizer] > 0.f ||
                            eventFade[SoundTheme::Synthesizer] > 0.f;
        bool sakuraAudible = sakuraSelected || musicFade[SoundTheme::Sakura] > 0.f ||
                             eventFade[SoundTheme::Sakura] > 0.f;
        musicFade.advance(theme, uint32_t(sr * 4));
        eventFade.advance(theme, uint32_t(sr * .08f));
        float acoustic = musicFade[SoundTheme::Acoustic], immediate = eventFade[SoundTheme::Acoustic];
        float sakuraWaterGain = sakuraAudible ? sakura->waterBedWeight() : 0.f;
        float bedGain = std::max(smoothBedGain * startupGain * acoustic + sakuraWaterGain,
                                 bedPreviewEnv * 1.15f * immediate);

        // Layer 1: Slowly evolving deep-ocean bed (multi-timescale loudness, frequency & texture drift).
        // Six independent wrapped LFOs with irrational-ish periods (37s, 59s, 73s, 83s, 113s, 149s) — zero wrap jumps.
        // Update slow bed LFOs, filter coefficients, and reverb settings at control rate (every 32 samples).
        const bool controlTick = !bedControlReady || controlFrame == 0;
        if (++controlFrame == controlStride)
            controlFrame = 0;
        if (controlTick) {
            if (bedControlReady) {
                const float dtCtrl = float(controlStride) * invSr;
                bedPhase1 += 2 * pi * (1.f / 37.f) * dtCtrl;
                bedPhase2 += 2 * pi * (1.f / 59.f) * dtCtrl;
                bedPhase3 += 2 * pi * (1.f / 83.f) * dtCtrl;
                bedPhase4 += 2 * pi * (1.f / 113.f) * dtCtrl;
                bedPhase5 += 2 * pi * (1.f / 149.f) * dtCtrl;
                bedPhase6 += 2 * pi * (1.f / 73.f) * dtCtrl;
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
            }
            // Slow ocean tide gently breathes overall bed loudness between ~0.48x and ~1.18x over minutes.
            ctrlTideA = .5f + .5f * std::sin(bedPhase3);
            float tideB = .5f + .5f * std::sin(bedPhase5 + 1.3f);
            ctrlOceanTide = .48f + .70f * (.65f * ctrlTideA + .35f * tideB);
            // Follow the front of the shoal with a soft attack and a longer
            // receding wash. Only the two aggregate levels cross threads.
            auto follow = [&](float now, float target) {
                float rate = target > now ? 4.f : 1.45f;
                return mix(now, target, rate * controlStride * invSr);
            };
            smoothRush = {follow(smoothRush.x, targetRush.x), follow(smoothRush.y, targetRush.y)};
            ctrlRush = smoothRush * rushScale;
            {
                const float dtCtrl = float(controlStride) * invSr;
                if (!bedControlReady) {
                    finBase = smoothRush;
                    finSweep = {};
                } else {
                    finBase = {flushDenormal(mix(finBase.x, smoothRush.x, 1.05f * dtCtrl)),
                               flushDenormal(mix(finBase.y, smoothRush.y, 1.05f * dtCtrl))};
                    auto sweepFollow = [&](float now, float surge) {
                        float wish = clamp(surge * 5.2f, 0.f, 1.f);
                        float rate = wish > now ? 9.5f : 2.1f;
                        return flushDenormal(mix(now, wish, rate * dtCtrl));
                    };
                    finSweep = {sweepFollow(finSweep.x, std::max(0.f, smoothRush.x - finBase.x)),
                                sweepFollow(finSweep.y, std::max(0.f, smoothRush.y - finBase.y))};
                    float sweepMean = .5f * (finSweep.x + finSweep.y);
                    eddyPhase1 += 2 * pi * .41f * dtCtrl;
                    eddyPhase2 += 2 * pi * (5.3f + 2.4f * sweepMean) * dtCtrl;
                    eddyPhase3 += 2 * pi * (8.7f + 3.1f * sweepMean) * dtCtrl;
                    if (eddyPhase1 > 2 * pi)
                        eddyPhase1 -= 2 * pi;
                    if (eddyPhase2 > 2 * pi)
                        eddyPhase2 -= 2 * pi;
                    if (eddyPhase3 > 2 * pi)
                        eddyPhase3 -= 2 * pi;
                }
                float slowL = .5f + .5f * std::sin(eddyPhase1 + .7f * std::sin(bedPhase1 * 3.f));
                float slowR = .5f + .5f * std::sin(eddyPhase1 + 1.9f + .7f * std::sin(bedPhase2 * 3.f));
                ctrlEddyBurbleL =
                    .5f + .5f * (.56f * std::sin(eddyPhase2 + .9f * std::sin(eddyPhase1 * 2.f)) +
                                 .44f * std::sin(eddyPhase3));
                ctrlEddyBurbleR =
                    .5f + .5f * (.56f * std::sin(eddyPhase2 + 1.7f + .9f * std::sin(eddyPhase1 * 2.f + 1.f)) +
                                 .44f * std::sin(eddyPhase3 + 2.2f));
                ctrlEddyCutL = 142.f + 88.f * slowL + finSweep.x * (95.f + 215.f * ctrlEddyBurbleL);
                ctrlEddyCutR = 150.f + 92.f * slowR + finSweep.y * (95.f + 215.f * ctrlEddyBurbleR);
                ctrlEddyQL = 1.70f + .42f * slowL + 1.85f * finSweep.x;
                ctrlEddyQR = 1.70f + .42f * slowR + 1.85f * finSweep.y;
                ctrlVeilCutL = 395.f + 295.f * finSweep.x;
                ctrlVeilCutR = 395.f + 295.f * finSweep.y;
            }
            float shoalPassing = .5f * (smoothRush.x + smoothRush.y) * shoal;
            float curMod = (.72f + .32f * smoothCurrent) * (1.08f - .16f * smoothCalm);

            // Drifting low pressure rumble, stereo-breathing mid wash, and subtle silk-current texture.
            // One continuous noise source and filter history through every change of habitat.
            float surge = .5f + .5f * std::sin(5 * bedPhase1 + .7f * std::sin(bedPhase2));
            float pressure = .5f + .5f * std::sin(3 * bedPhase2 + 1.3f * std::sin(bedPhase4));
            curMod *= 1.f + .075f * drift + reef * (.16f * surge - .08f);
            float lowCut = (94.f + 46.f * std::sin(bedPhase1) + 14.f * std::sin(bedPhase4)) * curMod *
                           (1.f + .35f * ice - .19f * vents + .18f * cave + .48f * reef - .20f * voyageBed);
            float midDrift = .16f * std::sin(bedPhase2);
            float midBase = (255.f + 125.f * std::sin(bedPhase6 + .8f) + 35.f * std::sin(bedPhase5)) * curMod *
                            (1.f + .65f * ice - .18f * vents + .34f * cave + .62f * reef - .43f * roots -
                             .30f * voyageBed);
            float midQ = 1.15f + .85f * (.5f + .5f * std::sin(bedPhase4 + .6f));
            midQ += 2.1f * cave + 1.2f * vents * pressure - .32f * reef - .38f * voyageBed +
                    roots * (2.3f + 1.5f * surge);
            float silkCut = (740.f + 320.f * std::sin(bedPhase4 + 2.1f)) * curMod *
                            (1.f + 1.15f * ice + .45f * vents + .24f * cave + .92f * reef - .32f * voyageBed);
            silkCut *= 1.f + .28f * shoal + .72f * shoalPassing;
            float silkQ = 2.f - .8f * reef - .56f * shoal - .52f * voyageBed;
            ctrlSilkAmt = std::pow(std::max(0.f, .5f + .5f * std::sin(bedPhase4 - .4f)), 2.2f) *
                          std::max(0.f, .048f + .03f * ice + .012f * reef - .042f * voyageBed);
            ctrlSilkAmt += shoal * (.017f + .015f * surge) +
                           vents * (.018f + .048f * pressure * pressure) + reef * (.018f + .04f * surge);

            bedLowL.setParams(lowCut, .85f, sr);
            bedLowR.setParams(lowCut * (1.f + .06f * std::sin(bedPhase3)), .85f, sr);
            bedMidL.setParams(midBase * (1.f + midDrift), midQ, sr);
            bedMidR.setParams(midBase * (1.f - midDrift), midQ, sr);
            bedHighL.setParams(silkCut, silkQ, sr);
            bedHighR.setParams(silkCut * 1.07f, silkQ, sr);

            ctrlSubShift = .5f + .5f * std::sin(bedPhase5);
            ctrlSubBlend = ice + .36f * cave + .82f * reef + .70f * voyageBed;
            ctrlSubScale = 1.f + .26f * vents * pressure - .62f * reef - .55f * kelp - .82f * roots -
                           .62f * shoal + .28f * voyageBed;
            ctrlSway = .14f * std::sin(bedPhase2 + 1.1f);
            ctrlLowWeight = (.24f - .135f * ice + .036f * vents - .073f * cave - .148f * reef -
                             .10f * shoal - .095f * voyageBed + .045f * wreckBed);
            ctrlMidWeight = (.085f - .007f * ice + .03f * cave + .028f * reef * surge - .058f * voyageBed -
                             .018f * wreckBed);
            // Pull the Reef and Open Voyage noise wash back so Open Voyage glides in hiss-free stillness
            // supported by a luminous harmonic floor.
            ctrlWash = 1.f - .25f * reef - kelp * (.42f - .10f * surge) - .38f * fall - .46f * roots -
                       .74f * voyageBed - .28f * wreckBed;
            ctrlSilkRev = (.8f + .55f * ice + .42f * cave - .22f * reef - .25f * voyageBed + .24f * wreckBed);
            synth->tune(room, ctrlRush);
            sakura->tune(room, ctrlRush);
            ctrlRevDamp = .32f + .26f * ice - .12f * vents + .11f * cave + .33f * reef - .06f * kelp +
                          .12f * voyageBed - .18f * voyageBed * acoustic + .06f * wreckBed;
            ctrlRevFb = .855f + .03f * ice - .045f * vents + .045f * cave - .14f * reef - .065f * kelp +
                        .057f * fall - .11f * roots - .063f * shoal + .016f * voyageBed +
                        .022f * voyageBed * acoustic + .048f * wreckBed;
            ctrlRevMod = 5.5f - 1.9f * ice + 1.8f * vents - 2.f * reef - .8f * voyageBed +
                         2.2f * voyageBed * acoustic + .8f * wreckBed;
            ctrlWetMix = .88f + .06f * ice + .09f * cave - .18f * reef + .15f * fall + .05f * voyageBed +
                         .09f * voyageBed * acoustic + .12f * wreckBed;
            // A slightly longer, more diffuse tail for the score. Preserve
            // the relative room lengths and the acoustic theme's dry balance.
            float synthBlend = musicFade[SoundTheme::Synthesizer];
            ctrlRevFb += (.036f + .023f * reef + .018f * roots) * synthBlend;
            ctrlWetMix += .095f * synthBlend;
            ctrlRevMod += 1.1f * synthBlend;
            float sakuraBlend = musicFade[SoundTheme::Sakura];
            if (sakuraBlend > 0.f) {
                const auto &rc = sakura->roomColour();
                ctrlRevDamp = mix(ctrlRevDamp, rc.damp, sakuraBlend);
                ctrlRevFb = mix(ctrlRevFb, rc.feedback, sakuraBlend);
                ctrlRevMod = mix(ctrlRevMod, rc.modDepth, sakuraBlend);
                ctrlWetMix = mix(ctrlWetMix, rc.wetMix, sakuraBlend);
            }
            bedControlReady = true;
        }

        float nL = nextPink(pinkL), nR = nextPink(pinkR);
        float lp1L, bp1L, hp1L, lp1R, bp1R, hp1R;
        float lp2L, bp2L, hp2L, lp2R, bp2R, hp2R;
        float lp3L, bp3L, hp3L, lp3R, bp3R, hp3R;

        bedLowL.stepPrepared(nL, lp1L, bp1L, hp1L);
        bedLowR.stepPrepared(nR, lp1R, bp1R, hp1R);
        bedMidL.stepPrepared(nL, lp2L, bp2L, hp2L);
        bedMidR.stepPrepared(nR, lp2R, bp2R, hp2R);
        bedHighL.stepPrepared(nL, lp3L, bp3L, hp3L);
        bedHighR.stepPrepared(nR, lp3R, bp3R, hp3R);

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
        float deepSub = (std::sin(subPhase1) * (.55f + .2f * (1.f - ctrlSubShift)) +
                         std::sin(subPhase2) * (.25f + .2f * ctrlSubShift) +
                         std::sin(subPhase3) * (.14f * ctrlTideA)) *
                        (.012f + .014f * ctrlTideA);
        float glacialSub = (std::sin(iceSubPhase1) * (.48f + .18f * (1.f - ctrlSubShift)) +
                            std::sin(iceSubPhase2) * (.32f + .18f * ctrlSubShift) +
                            std::sin(iceSubPhase3) * (.22f * ctrlTideA)) *
                           (.007f + .009f * ctrlTideA);
        float subFloor = mix(deepSub, glacialSub, ctrlSubBlend) * ctrlSubScale;
        float bedL =
            (ctrlWash * (lp1L * ctrlLowWeight * (1.f - ctrlSway) + bp2L * ctrlMidWeight + bp3L * ctrlSilkAmt) +
             subFloor) *
            ctrlOceanTide;
        float bedR =
            (ctrlWash * (lp1R * ctrlLowWeight * (1.f + ctrlSway) + bp2R * ctrlMidWeight + bp3R * ctrlSilkAmt) +
             subFloor) *
            ctrlOceanTide;

        // Silver Tide's baitball sweeps dry high water close to the glass; Open Voyage's
        // lone turtle glides through a warm submerged current with a soft eddy gurgle on fin sweeps.
        float voyageUnderRevL = 0.f, voyageUnderRevR = 0.f;
        if (voyageBed > 0.f) {
            float eLpL, eBpL, eHpL, eLpR, eBpR, eHpR;
            voyageEddyL.stepControl(nL, ctrlEddyCutL, ctrlEddyQL, sr, controlTick, eLpL, eBpL, eHpL);
            voyageEddyR.stepControl(nR, ctrlEddyCutR, ctrlEddyQR, sr, controlTick, eLpR, eBpR, eHpR);

            float flowL = (.54f * eLpL + .40f * eBpL) * (.76f + .34f * ctrlOceanTide) * (1.f + .44f * smoothRush.x);
            float flowR = (.54f * eLpR + .40f * eBpR) * (.76f + .34f * ctrlOceanTide) * (1.f + .44f * smoothRush.y);
            float swirlL = eBpL * (.68f * finSweep.x * (.46f + .76f * ctrlEddyBurbleL));
            float swirlR = eBpR * (.68f * finSweep.y * (.46f + .76f * ctrlEddyBurbleR));

            float sweepMean = .5f * (finSweep.x + finSweep.y);
            gurgleTimer -= invSr;
            if (gurgleTimer <= 0.f) {
                ++gurgleSeq;
                uint32_t h = gurgleSeq * 0x9e3779b9u;
                h ^= h >> 16;
                h *= 0x85ebca6bu;
                h ^= h >> 13;
                float u0 = float(h & 0x3ffu) * (1.f / 1024.f);
                float u1 = float((h >> 10) & 0x3ffu) * (1.f / 1024.f);
                float u2 = float((h >> 20) & 0x3ffu) * (1.f / 1024.f);
                // Occasional quick fluid doublet followed by a wider eddy pause.
                gurgleTimer = (u0 < .38f ? .058f : .105f) + .095f * u0;
                if (sweepMean > .12f) {
                    auto &g = gurgleGrains[gurgleSeq & 1u];
                    g.age = 0.f;
                    g.dur = .105f + .055f * u1;
                    g.freq = 235.f + 255.f * (u1 * u1) + 48.f * sweepMean;
                    g.amp = smoothstep01((sweepMean - .12f) / .52f) * (.58f + .42f * u2);
                    float bias = clamp((finSweep.y - finSweep.x) * 1.4f + .48f * (u2 - .5f), -.78f, .78f);
                    g.panL = .5f * (1.f - bias);
                    g.panR = .5f * (1.f + bias);
                }
            }

            float pocketL = 0.f, pocketR = 0.f;
            float nMid = .5f * (nL + nR);
            for (auto &g : gurgleGrains) {
                if (g.amp <= 0.f)
                    continue;
                g.age += invSr;
                if (g.age >= g.dur) {
                    g.amp = 0.f;
                    continue;
                }
                float env = smoothstep01(g.age / .015f) * decayExp(g.age * 22.f) *
                            smoothstep01((g.dur - g.age) / .030f) * g.amp;
                float f = g.freq * (1.f + .28f * (1.f - decayExp(g.age * 21.f)));
                g.phase += 2 * pi * f * invSr;
                if (g.phase > 2 * pi)
                    g.phase -= 2 * pi;
                float lpG, bpG, hpG;
                g.svf.stepControl(nMid, f, 5.4f, sr, controlTick, lpG, bpG, hpG);
                float pocket = (bpG * 1.05f + std::sin(g.phase) * .115f) * env;
                pocketL += pocket * g.panL;
                pocketR += pocket * g.panR;
            }

            float vLpL, vBpL, vHpL, vLpR, vBpR, vHpR;
            voyageVeilL.stepControl(flowL * .84f + swirlL + pocketL * 1.25f, ctrlVeilCutL, .74f, sr, controlTick,
                                    vLpL, vBpL, vHpL);
            voyageVeilR.stepControl(flowR * .84f + swirlR + pocketR * 1.25f, ctrlVeilCutR, .74f, sr, controlTick,
                                    vLpR, vBpR, vHpR);
            float underL = vLpL * (.034f * voyageBed);
            float underR = vLpR * (.034f * voyageBed);
            bedL += underL;
            bedR += underR;
            voyageUnderRevL = (vLpL - flowL * .55f) * (.021f * voyageBed);
            voyageUnderRevR = (vLpR - flowR * .55f) * (.021f * voyageBed);
        } else if (voyageEddyL.ic1eq != 0.f || voyageEddyR.ic1eq != 0.f ||
                   voyageVeilL.ic1eq != 0.f || voyageVeilR.ic1eq != 0.f) {
            voyageEddyL.ic1eq = voyageEddyL.ic2eq = 0.f;
            voyageEddyR.ic1eq = voyageEddyR.ic2eq = 0.f;
            voyageVeilL.ic1eq = voyageVeilL.ic2eq = 0.f;
            voyageVeilR.ic1eq = voyageVeilR.ic2eq = 0.f;
            for (auto &g : gurgleGrains) {
                g.amp = 0.f;
                g.svf.ic1eq = g.svf.ic2eq = 0.f;
            }
        }
        bedL += smoothRush.x * (shoal * (.045f * bp2L + .135f * bp3L) + voyageBed * (.022f * lp1L));
        bedR += smoothRush.y * (shoal * (.045f * bp2R + .135f * bp3R) + voyageBed * (.022f * lp1R));
        float dryL = bedL * bedGain;
        float dryR = bedR * bedGain;
        float revInL =
            ((bp2L * .055f + bp3L * ctrlSilkAmt * ctrlSilkRev) * ctrlOceanTide * ctrlWash + voyageUnderRevL) *
            bedGain;
        float revInR =
            ((bp2R * .055f + bp3R * ctrlSilkAmt * ctrlSilkRev) * ctrlOceanTide * ctrlWash + voyageUnderRevR) *
            bedGain;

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
                const auto &tap = tapTones[v.biome];
                float ring = (1.f - decayExp(420.f * v.age)) * decayExp(tap.decay * v.age);
                float highs = ring * tap.brightness * decayExp(.8f * tap.decay * v.age);
                float thump = (1.f - decayExp(280.f * v.age)) * decayExp(28.f * v.age);
                float third = v.freq * tap.third;
                float tone = .62f * ring * v.oscillate(0, v.freq, invSr) +
                             .26f * highs * v.oscillate(1, v.freq * tap.second, invSr) +
                             tap.impactGain * thump * v.oscillate(3, v.paramA, invSr);
                if (third < .48f * sr)
                    tone += .09f * highs * v.oscillate(2, third, invSr);
                // A close metallic beat in the vents, a softer cavity ringing
                // below the glass at the skeleton.
                if (v.biome == 2)
                    tone += .21f * highs * v.oscillate(4, v.freq + 8.f, invSr);
                else if (v.biome == 6)
                    tone += .29f * ring * smoothstep01(v.age * 17.f) * v.oscillate(4, v.freq * .51f, invSr);
                sample = tone * v.gain;
                wetSend = tap.wet;
                break;
            }
            case SoundCue::FeedDrop: {
                const auto &drop = feedTones[v.biome];
                // Each droplet has its own phase. The small cluster still
                // occupies just one voice and stays at the feeding position.
                auto bubble = [&](size_t phase, float delay, float ratio) {
                    float t = v.age - delay * v.paramC;
                    if (t < 0 || t >= drop.seconds)
                        return 0.f;
                    float x = t / drop.seconds;
                    float env = std::sin(pi * x) * std::exp(-1.96f * x);
                    return env * v.oscillate(phase, v.freq * ratio * std::exp(t * v.paramB), invSr);
                };
                float drops = bubble(0, 0, 1);
                switch (v.biome) {
                case 2: // Uneven vent burble
                    drops += .69f * bubble(3, .064f, .83f) + .44f * bubble(4, .17f, 1.28f);
                    break;
                case 3: // A single drop returning from the stone
                    drops += .42f * bubble(3, .31f, .99f);
                    break;
                case 4: // A tiny rising reef figure
                    drops += .65f * bubble(3, .10f, 1.25f) + .42f * bubble(4, .19f, 1.5f);
                    break;
                case 5: // Two hollow floats
                    drops += .53f * bubble(3, .18f, .75f);
                    break;
                case 6: // A sinking answer
                    drops += .34f * bubble(3, .26f, .72f);
                    break;
                case 9: // Two unhurried pelagic droplets opening across a fifth
                    drops += .52f * bubble(3, .16f, 1.335f);
                    break;
                }
                float mist = (1.f - decayExp(9.f * v.age)) * decayExp(v.age * drop.bloomDecay);
                float bloom = .36f * v.oscillate(1, v.paramA, invSr) +
                              .18f * v.oscillate(2, v.paramA * 1.5f, invSr);
                sample = (.65f * drops + bloom * mist) * v.gain;
                wetSend = drop.wet;
                break;
            }
            case SoundCue::MedusaGong: {
                // Soft-attack distant bronze gong (deep ocean) or pure crystal singing-bowl bloom (Subglacial Vault).
                bool g = v.biome == 1;
                float attack = smootherstep01(v.age / .48f);
                float pitchSag = 1.f + v.paramA * decayExp(v.age * 1.6f);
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
                    sum += std::sin(v.phases[k]) * amps[k] * decayExp(v.age * decays[k]);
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
                v.phases[1] = flushDenormal(v.phases[1] * std::exp(-invSr * 440.f));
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
                v.filterA.stepControl(raw, cutoff, g ? .9f : 1.3f, sr, controlTick, lp, bp, hp);
                sample = lp * v.gain;
                wetSend = g ? .88f : .80f;
                break;
            }
            case SoundCue::WhaleCall:
                sample = singWhale(v, u, invSr, controlTick);
                wetSend = v.biome == openVoyage ? 1.02f : .93f;
                break;
            case SoundCue::ContrabassFlute:
                sample = playContrabassFlute(v, invSr, controlTick);
                wetSend = 1.04f;
                break;
            case SoundCue::Handpan:
                sample = playHandpan(v, invSr);
                wetSend = .98f;
                break;
            case SoundCue::SilkHarmonics:
                sample = playSilkHarmonics(v, invSr);
                wetSend = .98f;
                break;
            case SoundCue::KelpFloats:
            case SoundCue::MarimbaRipple:
            case SoundCue::TideChimes:
                sample = playRipple(v);
                wetSend = v.cue == SoundCue::MarimbaRipple ? .62f : .8f;
                break;
            case SoundCue::GlassChoir:
                sample = playGlassArmonica(v, invSr, controlTick);
                wetSend = (v.biome == 4 || v.biome == 7) ? .82f : (v.biome == 5 ? .86f : .94f);
                break;
            case SoundCue::WindChimes:
            case SoundCue::CanopyRain:
            case SoundCue::CanopyWind:
            case SoundCue::DistantBirds:
            case SoundCue::LeafDrops:
            case SoundCue::BoneResonance:
            case SoundCue::FrondBrush:
            case SoundCue::Trautonium:
            case SoundCue::TrumpetMarine:
            case SoundCue::IceFracture:
            case SoundCue::CaveDrops:
            case SoundCue::ReefCrackle:
            case SoundCue::VentBubbles:
                sample = playInstrument(v, u, invSr, controlTick);
                wetSend = v.cue == SoundCue::ReefCrackle ? .64f : .90f;
                break;
            case SoundCue::IceResonance: {
                // Descending Antarctic under-ice FM sweep (cleaner harmonic shimmer in Subglacial Vault).
                bool g = v.biome == 1;
                float fadeIn = smootherstep01(v.age / 2.1f);
                float fadeOut = smootherstep01((v.duration - v.age) / 2.5f);
                float env = fadeIn * fadeOut;
                if (controlTick || v.filterA.cachedSr <= 0.f)
                    v.paramC = v.freq * std::exp(v.colour * std::pow(u, .82f));
                float sweep = v.paramC;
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
                v.filterA.stepControl(carrier, cut, g ? .95f : 1.15f, sr, controlTick, lp, bp, hp);
                sample = lp * env * v.gain;
                wetSend = g ? .96f : .94f;
                break;
            }
            case SoundCue::Shakuhachi: {
                // Expressive multi-gesture Japanese shakuhachi:
                // Deep biomes: hollow bamboo wind (muraiki/ro-on) -> woody waveguide tone -> meri bend.
                // Use a lighter, airier articulation in the Vault and Silver Tide.
                bool g = v.biome == 1 || v.biome == silverTide || v.biome == openVoyage;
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
                v.boreLp = flushDenormal(v.boreLp + (boreOut - v.boreLp) * (g ? .50f : .38f));
                float refl = flushDenormal(v.boreLp - v.dcX + .994f * v.dcY);
                v.dcX = v.boreLp;
                v.dcY = refl;

                float rawAir = nextRandom();
                // 1) Tuned bamboo air-column cavity (hollow pitched wind even at zero waveguide tone).
                float lpCav, bpCav, hpCav;
                v.filterA.stepControl(rawAir, pitch, g ? 11.f : 7.5f, sr, controlTick, lpCav, bpCav, hpCav);
                // 2) Embouchure edge-tone air hiss (utaguchi breath texture).
                float lpAir, bpAir, hpAir;
                v.filterB.stepControl(rawAir, pitch * 2.55f, g ? 2.1f : 1.45f, sr, controlTick, lpAir, bpAir, hpAir);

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
                v.bore[v.boreIdx] = flushDenormal(clamp(drive * (.92f * jetNonlin + .52f * refl), -1.5f, 1.5f));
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
                v.filterC.stepControl(sig, bodyCutoff, .72f, sr, controlTick, lpOut, bpOut, hpOut);
                sample = lpOut * v.gain;
                wetSend = g ? .95f : .93f;
                break;
            }
            case SoundCue::WaterBedPreview:
                break;
            }

            // The ocean fades in slowly, but clicks should answer straight away.
            bool interaction = v.cue == SoundCue::GlassTap || v.cue == SoundCue::FeedDrop;
            float voiceFade = v.preview || interaction ? immediate : startupGain * acoustic;
            if (!v.preview && !(mask & v.classBit)) {
                v.release = std::max(0.f, v.release - invSr * (v.biome == activeBiome ? 2.f : .18f));
                if (v.release <= 0.f)
                    v.active = false;
            } else if (v.release < 1.f) {
                v.release = std::min(1.f, v.release + invSr * 2.f);
            }
            sample *= voiceFade * smoothstep01(v.release) * smoothstep01((v.duration - v.age) * 20.f);

            // Equal-power stereo panning. Distant calls travel as they recede.
            float pan = v.pan;
            if (v.cue == SoundCue::WhaleCall)
                pan = clamp(pan + v.paramC * u, -1, 1);
            else if (v.cue == SoundCue::FrondBrush || v.cue == SoundCue::CanopyWind)
                pan = clamp(pan + v.paramC * std::sin(2 * pi * u), -1, 1);
            else if (v.cue == SoundCue::ContrabassFlute)
                pan = clamp(pan + v.paramC * std::sin(pi * u), -1.f, 1.f);
            else if (v.strikeCount > 1 && v.strikes[v.strikeCount - 1].start > 0.f)
                pan = clamp(pan + v.paramC * (smoothstep01(v.age / v.strikes[v.strikeCount - 1].start) - .5f),
                            -1, 1);
            if ((v.biome == silverTide || v.biome == openVoyage) &&
                (v.cue == SoundCue::GlassChoir || v.cue == SoundCue::Handpan) && !v.preview)
                pan = clamp(pan + .32f * (ctrlRush.y - ctrlRush.x), -1.f, 1.f);
            float angle = (pan + 1.f) * .25f * pi;
            float pL = std::cos(angle), pR = std::sin(angle);
            float drySend = 1.f - wetSend * .62f;
            if (v.cue == SoundCue::ContrabassFlute)
                drySend = v.preview ? .14f : .08f;
            else if (v.biome == openVoyage &&
                     (v.cue == SoundCue::Handpan || v.cue == SoundCue::SilkHarmonics ||
                      v.cue == SoundCue::WhaleCall || v.cue == SoundCue::GlassChoir))
                drySend = v.preview ? .22f : .15f;
            dryL += sample * pL * drySend;
            dryR += sample * pR * drySend;
            revInL += sample * pL * wetSend;
            revInR += sample * pR * wetSend;
        }

        if (synthAudible)
            synth->render(dryL, dryR, revInL, revInR, musicFade[SoundTheme::Synthesizer],
                          eventFade[SoundTheme::Synthesizer], startupGain, smoothCurrent, smoothCalm,
                          synthSelected);
        if (sakuraAudible)
            sakura->render(dryL, dryR, revInL, revInR, musicFade[SoundTheme::Sakura],
                           eventFade[SoundTheme::Sakura], startupGain, smoothCurrent, smoothCalm,
                           sakuraSelected);
        float wetL, wetR;
        reverb.process(revInL, revInR, wetL, wetR, sr, ctrlRevDamp, ctrlRevFb, ctrlRevMod, cave);
        float mixL = dryL + wetL * ctrlWetMix;
        float mixR = dryR + wetR * ctrlWetMix;
        // Master DC blocker keeps long meditative reverb tails centered cleanly at zero.
        float cleanL = flushDenormal(mixL - dcInL + .997f * dcOutL);
        dcInL = mixL;
        dcOutL = cleanL;
        float cleanR = flushDenormal(mixR - dcInR + .997f * dcOutR);
        dcInR = mixR;
        dcOutR = cleanR;
        // Apply master volume after soft-clipping so timbre stays consistent across volume levels.
        interleavedStereo[i * 2] = std::tanh(cleanL * 1.55f) * smoothGain;
        interleavedStereo[i * 2 + 1] = std::tanh(cleanR * 1.55f) * smoothGain;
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
