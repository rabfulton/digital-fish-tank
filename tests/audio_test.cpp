#include "audio.hpp"
#include "storage.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace tank;

namespace {
void require(bool ok, const char *reason) {
    if (!ok)
        throw std::runtime_error(reason);
}

void testMixes() {
    constexpr SoundClass signatures[] = {SoundClass::WhaleCall, SoundClass::IceFracture,
                                         SoundClass::VentBubbles, SoundClass::TrumpetMarine,
                                         SoundClass::ReefCrackle};
    static_assert(std::size(signatures) == biomes.size());
    SoundscapeEngine engine;
    for (int i = 0; i < int(biomes.size()); ++i) {
        engine.setEnvironment(1, 1, i);
        auto cfg = parseTankConfig(serializeTankConfig(defaultTankConfig(42, i)));
        require(cfg && cfg->biomeMix && cfg->soundMask == engine.classMask(), "biome mix round trip");
        require(cfg->soundMask & soundClassBit(signatures[i]), "missing biome signature");
        if (i == 2)
            require(cfg->soundMask & soundClassBit(SoundClass::Shakuhachi),
                    "Sulphur Spires default mix includes Shakuhachi Whisper");
        require((cfg->soundMask & soundClassBit(SoundClass::ReefCrackle)) ==
                    (i == 4 ? soundClassBit(SoundClass::ReefCrackle) : 0),
                "reef crackle confined to the reef");
        cfg->biomeMix = false;
        auto custom = parseTankConfig(serializeTankConfig(*cfg));
        require(custom && !custom->biomeMix && custom->soundMask == cfg->soundMask,
                "an explicit selection matching a preset must stay custom");
    }
    auto legacy = [](const std::string &keys) {
        return parseTankConfig("version = 1\nbiome = sunlit_reef\nsound_classes = " + keys + "\n");
    };
    auto full = legacy("water_bed deep_drone whale_call ice_resonance shakuhachi echolocation "
                       "medusa_gong glass_tap feed_drop");
    require(full && full->biomeMix && full->soundMask == defaultSoundMask(4), "old defaults migrate");
    auto whales = legacy("whale_call");
    require(whales && !whales->biomeMix && whales->soundMask == soundClassBit(SoundClass::WhaleCall),
            "old selections survive");
    auto none = legacy("none"), all = legacy("all");
    require(none && !none->biomeMix && none->soundMask == 0 && all && !all->biomeMix &&
                all->soundMask == allSoundClassesMask,
            "explicit all and none survive");
}

constexpr int rate = 16000;

void testAuditions() {
    std::vector<float> samples(2 * rate * 5);
    for (const auto &sc : soundClassCatalog) {
        require(soundClassForCue(sc.cue) == sc.id, "catalog cue mapping");
        SoundscapeEngine engine(rate);
        engine.setStartupFadeSeconds(0);
        engine.setClassMask(0);
        engine.render(samples.data(), 512);
        for (int i = 0; i < 1024; ++i)
            require(samples[i] == 0, "disabled bed audible on startup");
        engine.previewClass(sc.id);
        engine.render(samples.data(), samples.size() / 2);
        float peak = 0;
        for (float v : samples) {
            require(std::isfinite(v), "non-finite audition");
            peak = std::max(peak, std::abs(v));
        }
        require(peak > .003f && peak < .95f, sc.name.data());
    }
}

void testCalls() {
    // Compare the energy in the middle of a call to its shoulders. The two-breath
    // call pauses here, while the single arch is still singing at full strength.
    SoundscapeEngine engine(rate, 42);
    engine.setClassMask(0);
    std::vector<float> samples(2 * rate * 17);
    int splitCalls = 0;
    for (int i = 0; i < 6; ++i) {
        engine.previewClass(SoundClass::WhaleCall);
        engine.render(samples.data(), samples.size() / 2);
        auto energy = [&](int second) {
            double sum = 0;
            for (int j = second * 2 * rate; j < (second + 1) * 2 * rate; ++j)
                sum += samples[j] * samples[j];
            return sum;
        };
        bool split = false;
        for (int t = 4; t <= 7; ++t)
            if (energy(t) < .1 * std::min(energy(t - 2), energy(t + 2)))
                split = true;
        splitCalls += split;
    }
    require(splitCalls == 1, "expected one two-breath call per set of six");
}

void testTransitions() {
    constexpr int sr = 48000;
    SoundscapeEngine engine(sr);
    engine.setStartupFadeSeconds(0);
    engine.trigger(SoundCue::WhaleCall);
    std::vector<float> samples(sr * 2);
    float previous[2]{};
    // Retarget twice while a whale and the previous water transition are still active.
    for (int biome : {0, 0, 4, 4, 3, 3, 1, 1, 2, 2}) {
        engine.setEnvironment(1, 1, biome);
        engine.render(samples.data(), sr);
        for (size_t i = 0; i < samples.size(); ++i) {
            require(std::abs(samples[i] - previous[i % 2]) < .04f, "discontinuous biome change");
            previous[i % 2] = samples[i];
        }
    }

    // Include both autonomous crackle and a swell, with different callback boundaries.
    SoundscapeEngine a(rate), b(rate);
    a.setEnvironment(1, 1, 4);
    b.setEnvironment(1, 1, 4);
    constexpr int frames = rate * 18;
    std::vector<float> whole(2 * frames), chunks(2 * frames);
    a.render(whole.data(), frames);
    for (int pos = 0; pos < frames; pos += 347)
        b.render(chunks.data() + 2 * pos, std::min(347, frames - pos));
    require(whole == chunks, "scheduling depends on buffer size");
}
} // namespace

int main() {
    try {
        testMixes();
        testAuditions();
        testCalls();
        testTransitions();
    } catch (const std::exception &e) {
        std::cerr << "Audio test failed: " << e.what() << '\n';
        return 1;
    }
}
