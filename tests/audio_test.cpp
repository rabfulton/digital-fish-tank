#include "audio.hpp"
#include "storage.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <thread>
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
                                         SoundClass::ReefCrackle, SoundClass::FrondBrush,
                                         SoundClass::BoneResonance, SoundClass::CanopyRain,
                                         SoundClass::GlassChoir, SoundClass::ContrabassFlute,
                                         SoundClass::DeepDrone};
    static_assert(std::size(signatures) == biomes.size());
    SoundscapeEngine engine;
    for (int i = 0; i < int(biomes.size()); ++i) {
        engine.setEnvironment(1, 1, i);
        auto cfg = parseTankConfig(serializeTankConfig(defaultTankConfig(42, i)));
        require(cfg && cfg->soundMixes.bank(SoundTheme::Acoustic)[i].empty() &&
                    cfg->soundMixes.mask(i) == engine.classMask(),
                "biome mix round trip");
        require(cfg->soundMixes.mask(i) & soundClassBit(signatures[i]), "missing biome signature");
        for (auto cls : {SoundClass::GlassTap, SoundClass::FeedDrop})
            require(cfg->soundMixes.mask(i) & soundClassBit(cls), "missing default interaction sound");
        if (i == 2) {
            uint32_t m = cfg->soundMixes.mask(i);
            require((m & soundClassBit(SoundClass::Shakuhachi)) && (m & soundClassBit(SoundClass::WhaleCall)) &&
                        (m & soundClassBit(SoundClass::MedusaGong)) && (m & soundClassBit(SoundClass::Echolocation)),
                    "Sulphur Spires default mix matches expected sounds");
        }
        for (auto cls : {SoundClass::ReefCrackle, SoundClass::MarimbaRipple, SoundClass::TideChimes})
            require(bool(cfg->soundMixes.mask(i) & soundClassBit(cls)) == (i == 4),
                    "reef sounds confined to the reef");
        for (auto cls : {SoundClass::FrondBrush, SoundClass::KelpFloats})
            require(bool(cfg->soundMixes.mask(i) & soundClassBit(cls)) == (i == 5),
                    "kelp sounds confined to the forest");
        require(bool(engine.classMask() & soundClassBit(SoundClass::BoneResonance)) == (i == 6),
                "bone resonance is unique to the whale fall by default");
        for (auto cls : {SoundClass::CanopyRain, SoundClass::CanopyWind,
                         SoundClass::DistantBirds, SoundClass::LeafDrops, SoundClass::WindChimes})
            require(bool(engine.classMask() & soundClassBit(cls)) == (i == 7),
                    "surface sounds confined to the mangroves by default");
        for (auto cls : {SoundClass::ContrabassFlute, SoundClass::Handpan, SoundClass::SilkHarmonics})
            require(bool(engine.classMask() & soundClassBit(cls)) == (i == openVoyage),
                    "open voyage instruments confined to open voyage by default");
        if (i == 6) {
            uint32_t desired = 0;
            for (auto cls : {SoundClass::WaterBed, SoundClass::DeepDrone, SoundClass::WhaleCall,
                             SoundClass::Trautonium, SoundClass::TrumpetMarine, SoundClass::Echolocation,
                             SoundClass::Shakuhachi, SoundClass::BoneResonance, SoundClass::GlassTap,
                             SoundClass::FeedDrop})
                desired |= soundClassBit(cls);
            require(cfg->soundMixes.mask(i) == desired, "whale fall default mix");
        }
        if (i == 5)
            require(!(engine.classMask() & soundClassBit(SoundClass::WhaleCall)),
                    "kelp forest excludes whale calls");
        if (i == 4) {
            require(!(cfg->soundMixes.mask(i) & soundClassBit(SoundClass::Shakuhachi)),
                    "reef excludes the flute");
            require((cfg->soundMixes.mask(i) & soundClassBit(SoundClass::GlassChoir)) &&
                        (cfg->soundMixes.mask(i) & soundClassBit(SoundClass::GlassTap)),
                    "reef keeps both rubbed and struck glass");
        }
        cfg->soundMixes.bank(SoundTheme::Acoustic)[i].on = soundClassBit(SoundClass::WaterBed);
        auto custom = parseTankConfig(serializeTankConfig(*cfg));
        require(custom && !custom->soundMixes.bank(SoundTheme::Acoustic)[i].empty() &&
                    custom->soundMixes.mask(i) == cfg->soundMixes.mask(i),
                "an explicit selection matching a preset must stay custom");
    }
    auto legacy = [](const std::string &keys) {
        return parseTankConfig("version = 1\nbiome = sunlit_reef\nsound_classes = " + keys + "\n");
    };
    auto full = legacy("water_bed deep_drone whale_call ice_resonance shakuhachi echolocation "
                       "medusa_gong glass_tap feed_drop");
    require(full && full->soundMixes.bank(SoundTheme::Acoustic)[4].empty() &&
                full->soundMixes.mask(4) == defaultSoundMask(4),
            "old defaults migrate");
    auto whales = legacy("whale_call");
    require(whales && !whales->soundMixes.bank(SoundTheme::Acoustic)[4].empty() &&
                whales->soundMixes.mask(4) == soundClassBit(SoundClass::WhaleCall),
            "old selections survive");
    auto glass = legacy("glass_choir glass_tap");
    require(glass && !glass->soundMixes.bank(SoundTheme::Acoustic)[4].empty() &&
                glass->soundMixes.mask(4) ==
                    (soundClassBit(SoundClass::GlassChoir) | soundClassBit(SoundClass::GlassTap)),
            "existing glass selections survive the rename");
    auto none = legacy("none"), all = legacy("all");
    require(none && !none->soundMixes.bank(SoundTheme::Acoustic)[4].empty() &&
                none->soundMixes.mask(4) == 0 && all &&
                !all->soundMixes.bank(SoundTheme::Acoustic)[4].empty() &&
                all->soundMixes.mask(4) == allSoundClassesMask,
            "explicit all and none survive");
    none = parseTankConfig(serializeTankConfig(*none));
    all = parseTankConfig(serializeTankConfig(*all));
    require(none && none->soundMixes.bank(SoundTheme::Acoustic)[4].off == allSoundClassesMask && all &&
                all->soundMixes.bank(SoundTheme::Acoustic)[4].on == allSoundClassesMask,
            "explicit all and none remain pinned after migration");
}

void testDefaultUpdates() {
    constexpr int spires = 2, reef = 4;
    const auto flute = soundClassBit(SoundClass::Shakuhachi);
    const auto whale = soundClassBit(SoundClass::WhaleCall);
    const auto snaps = soundClassBit(SoundClass::ReefCrackle);
    const auto chimes = soundClassBit(SoundClass::TideChimes);
    auto stale = parseTankConfig("version = 1\nbiome = sunlit_reef\nsound_mix = biome\n"
                                 "sound_classes = water_bed shakuhachi glass_choir\n");
    require(stale && stale->soundMixes.mask(reef) == defaultSoundMask(reef),
            "automatic mix follows current defaults despite a stale snapshot");
    auto old = parseTankConfig("version = 1\nbiome = sulphur_spires\nsound_mix = custom\n"
                               "sound_classes = water_bed vent_bubbles\nsound = false\nvolume = 0.42\n");
    require(old &&
                old->soundMixes.mask(spires) ==
                    (soundClassBit(SoundClass::WaterBed) | soundClassBit(SoundClass::VentBubbles)) &&
                old->soundMixes.mask(reef) == defaultSoundMask(reef) && !old->soundEnabled &&
                std::abs(old->soundVolume - .42f) < .001f,
            "legacy edits stay local, preserving mute and volume");

    auto &mix = stale->soundMixes;
    mix.bank(SoundTheme::Acoustic)[spires].toggle(SoundClass::Shakuhachi, defaultSoundMask(spires));
    mix.bank(SoundTheme::Acoustic)[reef].toggle(SoundClass::ReefCrackle, defaultSoundMask(reef));
    mix.bank(SoundTheme::Acoustic)[reef].toggle(SoundClass::WhaleCall, defaultSoundMask(reef));
    auto saved = serializeTankConfig(*stale);
    require(saved.find("sound_override = sunlit_reef +whale_call -reef_crackle") != std::string::npos,
            "only changed switches belong in overrides");
    auto loaded = parseTankConfig(saved);
    require(loaded && loaded->soundMixes.mask(spires) == (defaultSoundMask(spires) & ~flute) &&
                loaded->soundMixes.mask(reef) == ((defaultSoundMask(reef) | whale) & ~snaps),
            "multiple habitat edits survive a save and reload");
    auto &edits = loaded->soundMixes.bank(SoundTheme::Acoustic)[reef];
    require(edits.apply(chimes | snaps) == (chimes | whale) && edits.apply(whale) == whale,
            "untouched sounds follow additions and removals, explicit choices never invert");
    edits.toggle(SoundClass::WhaleCall, defaultSoundMask(reef));
    edits.toggle(SoundClass::ReefCrackle, defaultSoundMask(reef));
    require(edits.empty() && !(loaded->soundMixes.mask(spires) & flute),
            "restoring the Reef defaults leaves the Spires alone");
}

constexpr int rate = 16000;

void testSilverTide() {
    // Compare identical noise sources after the shoal has passed on either side.
    std::vector<float> samples(2 * rate * 3);
    for (auto theme : {SoundTheme::Acoustic, SoundTheme::Synthesizer}) {
        auto layer = theme == SoundTheme::Acoustic ? soundClassBit(SoundClass::WaterBed)
                                                   : soundClassBit(SynthPatch::Haze);
        auto energy = [&](int biome, V2 rush, uint32_t mask) {
            SoundscapeEngine engine(rate, 42);
            engine.setStartupFadeSeconds(0);
            engine.setEnvironment(1, 1, biome, rush);
            engine.setMix(theme, mask);
            engine.render(samples.data(), samples.size() / 2);
            std::array<double, 2> sum{};
            for (size_t i = samples.size() / 2; i < samples.size(); ++i)
                sum[i % 2] += samples[i] * samples[i];
            return sum;
        };
        auto left = energy(silverTide, {1, 0}, layer);
        auto right = energy(silverTide, {0, 1}, layer);
        require(left[0] > 1.05 * right[0] && right[1] > 1.05 * left[1], "water follows a shoal in stereo");
        if (theme == SoundTheme::Synthesizer) {
            auto strings = soundClassBit(SynthPatch::Horizon);
            auto l = energy(silverTide, {1, 0}, strings);
            auto r = energy(silverTide, {0, 1}, strings);
            require(l[0] > r[0] && r[1] > l[1], "the strings follow the shoal");
        }
        require(energy(silverTide, {1, 1}, 0) == std::array<double, 2>{}, "shoal respects muted layers");
        require(energy(0, {1, 1}, layer) == energy(0, {}, layer), "shoal sound stays in Silver Tide");
    }

    SoundscapeEngine engine(rate, 42);
    engine.setEnvironment(1, 1, silverTide);
    engine.setClassMask(soundClassBit(SoundClass::GlassChoir));
    for (int i = 0; i < 3; ++i)
        engine.render(samples.data(), samples.size() / 2);
    require(*std::max_element(samples.begin(), samples.end()) > .001f, "glass bowls open the acoustic score");
}

void testInteractions() {
    std::vector<float> samples(rate); // Half a second of stereo, including the onset.
    for (auto cue : {SoundCue::GlassTap, SoundCue::FeedDrop}) {
        std::array<double, biomes.size()> brightness{};
        for (int i = 0; i < int(biomes.size()); ++i) {
            SoundscapeEngine engine(rate, 42);
            engine.setEnvironment(1, 1, i);
            engine.setClassMask(engine.classMask() & soundClassBit(soundClassForCue(cue)));
            engine.trigger(cue, -.7f);
            engine.render(samples.data(), samples.size() / 2);
            double left = 0, right = 0, difference = 0;
            for (size_t j = 0; j < samples.size(); j += 2) {
                float delta = samples[j] - (j ? samples[j - 2] : 0.f);
                difference += delta * delta;
                left += samples[j] * samples[j];
                right += samples[j + 1] * samples[j + 1];
            }
            require(left > .05 && left > right, "normal tap and feed events answer at the click during startup");
            // First-difference energy weights high frequencies, independent of overall gain.
            brightness[i] = difference / left;
        }
        for (int dark : {2, 6})
            require(brightness[dark] < .6 * brightness[0] && brightness[dark] < .6 * brightness[4],
                    "Spires and Whale Fall interactions stay darker than the Deep and Reef");
    }
}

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

void testReefPhrases() {
    // Compare equal-length windows in isolated previews. A wet rim takes time
    // to sing, while the tap should already have decayed by the second window.
    std::vector<float> samples(2 * rate * 5);
    auto preview = [&](SoundClass cls) {
        SoundscapeEngine engine(rate, 42);
        engine.setClassMask(0);
        engine.setEnvironment(1, 1, 4);
        engine.render(samples.data(), rate);
        engine.previewClass(cls);
        engine.render(samples.data(), samples.size() / 2);
    };
    auto energy = [&](int startMs, int durationMs) {
        double sum = 0;
        for (int i = 2 * rate * startMs / 1000; i < 2 * rate * (startMs + durationMs) / 1000; ++i)
            sum += samples[i] * samples[i];
        return sum;
    };
    preview(SoundClass::GlassChoir);
    require(energy(2000, 200) > 20 * energy(0, 200), "rim should bloom from a soft rub");
    preview(SoundClass::GlassTap);
    require(energy(0, 200) > 20 * energy(2000, 200), "tap should remain percussive");

    // A second group of marimba strikes follows the first. The much shorter
    // chimes tumble together, then leave room for the next phrase.
    preview(SoundClass::MarimbaRipple);
    require(energy(1800, 1500) > .08 * energy(0, 1500), "missing marimba answer");
    preview(SoundClass::TideChimes);
    require(energy(400, 400) > .03 * energy(0, 400) && energy(2000, 400) < .001 * energy(0, 400),
            "tide chimes should ripple briefly");
}

void testWindChimes() {
    // A breeze must move the clapper across the ring before the first strike.
    // Subsequent gusts should yield distinct envelopes, even on one instrument.
    SoundscapeEngine engine(rate, 42);
    engine.setEnvironment(1, 1, 7);
    engine.setClassMask(0);
    std::vector<float> samples(2 * rate * 8);
    double shortest = 1e9, longest = 0;
    for (int i = 0; i < 5; ++i) {
        engine.previewClass(SoundClass::WindChimes);
        engine.render(samples.data(), samples.size() / 2);
        if (!i)
            require(std::all_of(samples.begin(), samples.begin() + 2 * rate / 16,
                                [](float s) { return s == 0; }), "chime struck before clapper arrived");
        double attack = 0, tail = 0;
        for (size_t j = 0; j < samples.size(); ++j)
            (j < rate ? attack : tail) += samples[j] * samples[j];
        require(attack > .01 && std::isfinite(tail), "missing wind chime strike");
        shortest = std::min(shortest, tail / attack);
        longest = std::max(longest, tail / attack);
    }
    require(longest > 2 * shortest, "wind chime phrases should vary in sustain");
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
    for (int biome : {0, 0, 9, 9, 4, 4, 3, 3, 8, 8, 9, 9, 1, 1, 2, 2, 5, 5, 6, 6, 7, 7, 9, 9}) {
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

void testSynthMixes() {
    constexpr auto synth = SoundTheme::Synthesizer;
    auto cfg = defaultTankConfig(42, 7);
    auto baseline = cfg;
    auto &mix = cfg.soundMixes;
    mix.theme = synth;
    require(hasTankChanges(cfg, baseline), "theme change missing from save state");
    mix.active()[7].toggleBit(soundClassBit(SynthPatch::Velvet), defaultSoundMask(7, synth));
    mix.active()[7].toggleBit(soundClassBit(SynthPatch::Solitude), defaultSoundMask(7, synth));
    mix.active()[4].on = allSounds(synth);
    mix.active()[2].off = allSounds(synth);
    mix.theme = SoundTheme::Acoustic;
    require(hasTankChanges(cfg, baseline), "inactive theme changes ignored");
    require(mix.mask(7) == defaultSoundMask(7), "synth edits affected acoustic bank");
    mix.active()[7].toggle(SoundClass::CanopyRain, defaultSoundMask(7));
    mix.theme = synth;
    auto saved = serializeTankConfig(cfg);
    require(saved.find("synth_override = mangrove_roots +solitude -velvet") != std::string::npos &&
                saved.find("sound_override = mangrove_roots -canopy_rain") != std::string::npos,
            "wrong sound keys in bank");
    auto loaded = parseTankConfig(saved);
    require(loaded && loaded->soundMixes == mix, "two-theme mix round trip");
    auto retired = parseTankConfig(saved + "sound_theme = nocturne\nnocturne_override = mangrove_roots -all\n");
    require(retired && retired->soundMixes.theme == SoundTheme::Acoustic &&
                retired->soundMixes.banks == mix.banks,
            "retired theme should fall back to acoustic and keep both mixes");
    mix.active()[7] = {};
    require(mix.mask(7) == defaultSoundMask(7, synth) && mix.mask(4) == allSounds(synth) && !mix.mask(2) &&
                mix.mask(7, SoundTheme::Acoustic) != defaultSoundMask(7),
            "reset escaped its theme or biome");
    auto old = parseTankConfig("version = 1\nsound_mix = custom\nsound_classes = whale_call\n"
                               "synth_override = luminous_deep -horizon\n");
    require(old && old->soundMixes.theme == SoundTheme::Acoustic &&
                old->soundMixes.mask(0) == soundClassBit(SoundClass::WhaleCall),
            "synth edits suppressed legacy import");
}

void testSynthVoices() {
    constexpr auto synth = SoundTheme::Synthesizer;
    constexpr SynthPatch signatures[] = {SynthPatch::Solitude,  SynthPatch::Prism,     SynthPatch::Faultline,
                                         SynthPatch::Cathedral, SynthPatch::Afterglow, SynthPatch::Mirage,
                                         SynthPatch::Elegy,     SynthPatch::Velvet,    SynthPatch::Glint,
                                         SynthPatch::Wayfarer,  SynthPatch::Elegy};
    static_assert(std::size(signatures) == biomes.size());
    auto audible = [](const auto &audio) {
        double energy = 0;
        for (float x : audio) {
            require(std::isfinite(x) && std::abs(x) <= 1, "invalid synth sample");
            energy += x * x;
        }
        return energy > .001;
    };
    std::vector<float> audio(2 * rate * 15);
    for (int b = 0; b < int(biomes.size()); ++b) {
        SoundscapeEngine e(rate);
        e.setEnvironment(1, 1, b);
        for (int i = 0; i < int(biomes.size()); ++i)
            require(bool(defaultSoundMask(b, synth) & soundClassBit(signatures[i])) == (signatures[i] == signatures[b]),
                    "wrong synth signature for habitat");
        e.setMix(synth, soundClassBit(signatures[b]));
        e.render(audio.data(), audio.size() / 2);
        require(audible(audio), "silent scheduled signature");
    }
    audio.resize(rate * 2 * 2);
    for (size_t i = 0; i < synthCatalog.size(); ++i) {
        auto patch = synthCatalog[i].id;
        require(size_t(patch) == i, "patch order disagrees with UI");
        SoundscapeEngine e(rate);
        e.setMix(synth, 0);
        e.previewPatch(patch);
        e.render(audio.data(), audio.size() / 2);
        require(audible(audio) && !e.classMask(), "disabled synth preview failed or changed mix");
    }
    for (auto cue : {SoundCue::GlassTap, SoundCue::FeedDrop, SoundCue::MedusaGong}) {
        SoundscapeEngine e(rate);
        e.setMix(synth, 0);
        e.trigger(cue);
        e.render(audio.data(), audio.size() / 2);
        require(!audible(audio), "muted interaction leaked");
        auto patch = cue == SoundCue::GlassTap   ? SynthPatch::GlassPulse
                     : cue == SoundCue::FeedDrop ? SynthPatch::FeedingBloom
                                                 : SynthPatch::Halo;
        e.setMix(synth, soundClassBit(patch));
        e.trigger(cue, -.9f);
        e.render(audio.data(), audio.size() / 2);
        require(audible(audio), "interaction was not routed");
        double left = 0, right = 0;
        for (size_t i = 0; i < rate; i += 2) {
            left += audio[i] * audio[i];
            right += audio[i + 1] * audio[i + 1];
        }
        require(left > right, "interaction lost pan");
    }
}

void testSynthFeedInMix() {
    // Compare matched renders with and without the same open-water feed.
    // A nonzero but masked note still fails this check.
    for (int biome = 0; biome < int(biomes.size()); ++biome) {
        SoundscapeEngine bed(rate), feed(rate);
        std::vector<float> a(2 * rate), b(2 * rate);
        for (auto *e : {&bed, &feed}) {
            e->setEnvironment(1, 1, biome);
            e->setMix(SoundTheme::Synthesizer, defaultSoundMask(biome, SoundTheme::Synthesizer));
            for (int i = 0; i < 10; ++i)
                e->render(a.data(), rate);
        }
        feed.trigger(SoundCue::FeedDrop, 0.f, .9f);
        bed.render(a.data(), rate / 10);
        feed.render(b.data(), rate / 10);
        double backing = 0, onset = 0;
        for (int i = 0; i < rate / 5; ++i) {
            backing += a[i] * a[i];
            onset += (b[i] - a[i]) * (b[i] - a[i]);
        }
        require(onset > .65 * backing && onset > .1, "feeding cue buried under synth pad");
    }
}

void testSynthColour() {
    // The same held preview must retain its pitch and filter history at the
    // switch, then acquire the new room's colour while the note is playing.
    SoundscapeEngine vents(rate), reef(rate);
    std::vector<float> dark(2 * rate), light(2 * rate);
    for (auto *e : {&vents, &reef}) {
        e->setMix(SoundTheme::Synthesizer, 0);
        e->previewPatch(SynthPatch::Mirage);
        e->render(dark.data(), rate);
    }
    vents.setEnvironment(1, 1, 2);
    reef.setEnvironment(1, 1, 4);
    for (int second = 0; second < 8; ++second) {
        vents.render(dark.data(), rate);
        reef.render(light.data(), rate);
        if (!second)
            for (int i = 0; i < rate / 10; ++i)
                require(std::abs(dark[i] - light[i]) < .0001f, "sudden synth colour change");
    }
    auto brightness = [](const auto &x) {
        double energy = 0, difference = 0;
        for (size_t i = 2; i < x.size(); ++i) {
            energy += x[i] * x[i];
            difference += (x[i] - x[i - 2]) * (x[i] - x[i - 2]);
        }
        return difference / energy;
    };
    require(brightness(dark) < .9 * brightness(light), "Spires should filter more highs than Reef");
}

void testThemeTransitions() {
    constexpr auto synth = SoundTheme::Synthesizer;
    SoundscapeEngine a(rate, 17), b(rate, 17);
    std::vector<float> whole(rate * 2), chunks(rate * 2);
    float prev[2]{};
    for (int second = 0; second < 47; second++) {
        auto theme =
            (second == 0 || second == 3 || (second >= 36 && second < 42)) ? SoundTheme::Acoustic : synth;
        int biome = second < 33 ? 0 : second % int(biomes.size());
        if (second == 38)
            theme = synth;
        for (auto *e : {&a, &b}) {
            e->setEnvironment(1, 1, biome);
            e->setMix(theme, defaultSoundMask(biome, theme));
            if (second == 2)
                e->previewPatch(SynthPatch::Solitude);
            if (second == 34)
                e->trigger(SoundCue::FeedDrop);
        }
        a.render(whole.data(), rate);
        for (int pos = 0; pos < rate; pos += 347)
            b.render(chunks.data() + 2 * pos, std::min(347, rate - pos));
        require(whole == chunks, "theme fade or score depends on buffer boundaries");
        for (size_t i = 0; i < whole.size(); i++) {
            require(std::abs(whole[i] - prev[i % 2]) < .11f, "discontinuous theme change");
            prev[i % 2] = whole[i];
        }
    }
    a.setPaused(true);
    a.render(whole.data(), rate);
    require(whole.back() == 0, "synth pause");
    a.setPaused(false);
    a.setEnabled(false);
    a.render(whole.data(), rate);
    require(std::all_of(whole.begin(), whole.end(), [](float x) { return x == 0; }), "synth mute");
}

void testRingBuffer() {
    AudioRingBuffer ring(100);
    require(ring.capacity() == 128, "ring buffer capacity should round up to power of two");
    require(ring.availableRead() == 0 && ring.availableWrite() == 128, "initial ring counts");

    // Fill to capacity, confirm overflow writes return 0, then wrap around repeatedly.
    std::vector<float> in(200 * 2), out(200 * 2);
    for (size_t i = 0; i < 200; ++i) {
        in[i * 2] = float(i) + .25f;
        in[i * 2 + 1] = -float(i) - .75f;
    }
    require(ring.write(in.data(), 100) == 100, "first write");
    require(ring.write(in.data() + 200, 50) == 28, "write clamped to remaining space");
    require(ring.write(in.data(), 1) == 0, "full buffer rejects extra write");
    require(ring.availableRead() == 128 && ring.availableWrite() == 0, "full ring counts");

    require(ring.read(out.data(), 75) == 75, "partial read");
    for (size_t i = 0; i < 75; ++i)
        require(out[i * 2] == in[i * 2] && out[i * 2 + 1] == in[i * 2 + 1], "FIFO order before wrap");

    // Write across the physical end of the circular buffer.
    require(ring.write(in.data() + 128 * 2, 72) == 72, "wrapped write");
    require(ring.read(out.data() + 75 * 2, 125) == 125, "wrapped read");
    for (size_t i = 0; i < 200; ++i)
        require(out[i * 2] == in[i * 2] && out[i * 2 + 1] == in[i * 2 + 1], "FIFO order across wrap");
    require(ring.availableRead() == 0 && ring.read(out.data(), 10) == 0, "empty after drain");

    // Concurrent SPSC stress test with asymmetric chunk sizes.
    AudioRingBuffer spsc(512);
    constexpr size_t totalFrames = 65536;
    std::thread producer([&] {
        std::array<float, 193 * 2> chunk{};
        size_t sent = 0;
        while (sent < totalFrames) {
            size_t n = std::min(size_t(193), totalFrames - sent);
            for (size_t i = 0; i < n; ++i) {
                chunk[i * 2] = float(sent + i);
                chunk[i * 2 + 1] = -float(sent + i) - .5f;
            }
            size_t written = 0;
            while (written < n) {
                size_t w = spsc.write(chunk.data() + written * 2, n - written);
                if (w == 0)
                    std::this_thread::yield();
                written += w;
            }
            sent += n;
        }
    });
    std::array<float, 127 * 2> got{};
    size_t received = 0;
    while (received < totalFrames) {
        size_t n = std::min(size_t(127), totalFrames - received);
        size_t r = spsc.read(got.data(), n);
        if (r == 0) {
            std::this_thread::yield();
            continue;
        }
        for (size_t i = 0; i < r; ++i) {
            require(got[i * 2] == float(received + i) && got[i * 2 + 1] == -float(received + i) - .5f,
                    "concurrent SPSC frame mismatch");
        }
        received += r;
    }
    producer.join();
}

void testDenormals() {
    require(flushDenormal(1e-30f) == 0.f && flushDenormal(-1e-30f) == 0.f, "flushDenormal tiny values");
    require(flushDenormal(1e-6f) == 1e-6f, "flushDenormal preserves audible values");
    require(decayExp(1000.f) == 0.f && decayExp(32.f) == 0.f && decayExp(0.f) == 1.f, "decayExp bounds");

#if defined(__x86_64__) || defined(_M_X64) || defined(__SSE__) || (defined(_M_IX86_FP) && _M_IX86_FP >= 1) || \
    (defined(__aarch64__) && !defined(_MSC_VER))
    {
        ScopedFlushDenormals guard;
        volatile float tiny = std::numeric_limits<float>::min();
        volatile float half = 0.5f;
        volatile float sub = tiny * half;
        require(sub == 0.f, "hardware FTZ should flush subnormal results to zero");
    }
#endif

    // Render fast-decaying cues and long muted tails; output must stay finite and free of subnormals.
    SoundscapeEngine engine(48000.f, 42);
    engine.setStartupFadeSeconds(0.f);
    engine.setClassMask(0);
    for (auto cue : {SoundCue::Echolocation, SoundCue::GlassTap, SoundCue::ReefCrackle,
                     SoundCue::MarimbaRipple, SoundCue::KelpFloats})
        engine.trigger(cue, 0.f, 1.f, 1.f, true);
    std::vector<float> buf(48000 * 2);
    for (int sec = 0; sec < 4; ++sec) {
        if (sec == 2)
            engine.setEnabled(false);
        engine.render(buf.data(), 48000);
        for (float v : buf) {
            require(std::isfinite(v), "non-finite sample during denormal test");
            require(std::fpclassify(v) != FP_SUBNORMAL, "subnormal sample leaked from synth");
        }
    }
}

void testVolumeLinearity() {
    // Master volume applied after tanh soft-clipping scales output linearly without altering timbre.
    SoundscapeEngine full(rate, 42), half(rate, 42);
    full.setStartupFadeSeconds(0.f);
    half.setStartupFadeSeconds(0.f);
    full.setVolume(1.f);
    half.setVolume(.5f);
    full.setEnvironment(1, 1, 2);
    half.setEnvironment(1, 1, 2);
    for (auto cue : {SoundCue::Shakuhachi, SoundCue::Trautonium, SoundCue::VentBubbles, SoundCue::Echolocation}) {
        full.trigger(cue, 0.f, 1.2f, 1.f, true);
        half.trigger(cue, 0.f, 1.2f, 1.f, true);
    }
    // Settle smoothGain for 1 second, then compare waveform proportionality.
    std::vector<float> a(rate * 2), b(rate * 2);
    full.render(a.data(), rate);
    half.render(b.data(), rate);
    full.render(a.data(), rate);
    half.render(b.data(), rate);
    float maxErr = 0.f;
    float peak = 0.f;
    for (size_t i = 0; i < a.size(); ++i) {
        peak = std::max(peak, std::abs(a[i]));
        maxErr = std::max(maxErr, std::abs(b[i] - a[i] * .5f));
    }
    require(peak > .05f, "expected audible signal for volume linearity test");
    require(maxErr < 1e-4f, "master volume should scale output linearly after soft-clipper");

    // Verify chunk-size invariance in Sulphur Spires with overlapping voices too.
    SoundscapeEngine s1(rate, 77), s2(rate, 77);
    s1.setEnvironment(1, 1, 2);
    s2.setEnvironment(1, 1, 2);
    for (auto cue : {SoundCue::Shakuhachi, SoundCue::IceResonance, SoundCue::WhaleCall, SoundCue::Trautonium}) {
        s1.trigger(cue, .2f, 1.f, 1.f, true);
        s2.trigger(cue, .2f, 1.f, 1.f, true);
    }
    constexpr int frames = rate * 4;
    std::vector<float> w(frames * 2), c(frames * 2);
    s1.render(w.data(), frames);
    for (int pos = 0; pos < frames; pos += 193)
        s2.render(c.data() + pos * 2, std::min(193, frames - pos));
    require(w == c, "Sulphur Spires control-rate rendering depends on buffer size");
}

void testGlassArmonica() {
    // Verify biome-voiced Glass Armonica phrasing, brightness contrast, and variation across all habitats.
    std::array<double, biomes.size()> brightness{};
    std::vector<float> samples(2 * rate * 8);
    for (int biome = 0; biome < int(biomes.size()); ++biome) {
        SoundscapeEngine engine(rate, 42);
        engine.setStartupFadeSeconds(0.f);
        engine.setClassMask(0);
        engine.setEnvironment(1, 1, biome);
        engine.previewClass(SoundClass::GlassChoir);
        engine.render(samples.data(), samples.size() / 2);
        double energy = 0, diff = 0;
        float peak = 0;
        for (size_t i = 0; i < samples.size(); i += 2) {
            float l = samples[i], r = samples[i + 1];
            require(std::isfinite(l) && std::isfinite(r), "non-finite Glass Armonica sample");
            require(std::fpclassify(l) != FP_SUBNORMAL && std::fpclassify(r) != FP_SUBNORMAL,
                    "subnormal Glass Armonica sample");
            peak = std::max({peak, std::abs(l), std::abs(r)});
            energy += double(l) * l + double(r) * r;
            if (i > 0) {
                float dl = l - samples[i - 2];
                float dr = r - samples[i - 1];
                diff += double(dl) * dl + double(dr) * dr;
            }
        }
        require(peak > .02f && peak < .85f && energy > .5, "Glass Armonica preview audible in every biome");
        brightness[size_t(biome)] = diff / energy;
    }
    // Polar crystal Vault and Sunlit Reef should sit higher and brighter than the warmer Kelp and dark Whale Fall.
    require(brightness[1] > brightness[5] * 1.4 && brightness[1] > brightness[6] * 2.0,
            "Subglacial Vault Glass Armonica should shimmer brighter than Kelp and Whale Fall");
    require(brightness[4] > brightness[6] * 1.5,
            "Sunlit Reef Glass Armonica should sit brighter than Whale Fall");

    // Successive Glass Armonica phrases in the same biome should vary rather than repeating monotonically.
    SoundscapeEngine vary(rate, 99);
    vary.setStartupFadeSeconds(0.f);
    vary.setClassMask(0);
    vary.setEnvironment(1, 1, 1);
    std::vector<float> first(2 * rate * 6), second(2 * rate * 6);
    vary.previewClass(SoundClass::GlassChoir);
    vary.render(first.data(), first.size() / 2);
    vary.render(samples.data(), rate * 6); // Let tail settle
    vary.previewClass(SoundClass::GlassChoir);
    vary.render(second.data(), second.size() / 2);
    double diffEnergy = 0;
    for (size_t i = 0; i < first.size(); ++i) {
        double d = double(first[i]) - double(second[i]);
        diffEnergy += d * d;
    }
    require(diffEnergy > 1.0, "consecutive Glass Armonica phrases should vary");
}

void testOpenVoyage() {
    // Contrabass Flute opens the Open Voyage acoustic score and blooms smoothly from breath to wooden resonance.
    std::vector<float> samples(2 * rate * 10);
    {
        SoundscapeEngine engine(rate, 42);
        engine.setStartupFadeSeconds(0.f);
        engine.setEnvironment(1.f, 1.f, openVoyage);
        engine.setClassMask(soundClassBit(SoundClass::ContrabassFlute));
        engine.render(samples.data(), samples.size() / 2);
        float peak = 0.f;
        for (float s : samples)
            peak = std::max(peak, std::abs(s));
        require(peak > .01f, "Contrabass Flute opens the Open Voyage acoustic score");
    }

    // Isolated Contrabass Flute preview: soft chiff onset (never a step click), rich sustain, and phrase variety.
    {
        SoundscapeEngine engine(rate, 77);
        engine.setStartupFadeSeconds(0.f);
        engine.setClassMask(0);
        engine.setEnvironment(1.f, 1.f, openVoyage);
        std::vector<float> first(2 * rate * 11), second(2 * rate * 11);
        int splitPhrases = 0;
        for (int p = 0; p < 5; ++p) {
            auto &buf = (p == 0) ? first : second;
            engine.previewClass(SoundClass::ContrabassFlute);
            engine.render(buf.data(), buf.size() / 2);
            double early = 0, body = 0;
            for (int i = 0; i < 2 * rate / 10; ++i)
                early += double(buf[size_t(i)]) * buf[size_t(i)];
            for (int i = 2 * rate; i < 2 * rate + 2 * rate / 10; ++i)
                body += double(buf[size_t(i)]) * buf[size_t(i)];
            require(body > 12.0 * early, "Contrabass Flute should bloom smoothly from soft breath");

            // Check whether any of the 5 contours includes a living breath pause (ma) in the middle.
            auto secEnergy = [&](int sec) {
                double sum = 0;
                for (int i = sec * 2 * rate; i < (sec + 1) * 2 * rate; ++i)
                    sum += double(buf[size_t(i)]) * buf[size_t(i)];
                return sum;
            };
            for (int t = 3; t <= 7; ++t)
                if (secEnergy(t) < .38 * std::min(secEnergy(t - 2), secEnergy(t + 2)))
                    splitPhrases++;
            engine.render(samples.data(), rate * 3); // Let reverb tail settle between previews
        }
        require(splitPhrases >= 1, "Contrabass Flute repertoire includes two-breath phrasing");
        double diff = 0;
        for (size_t i = 0; i < first.size(); ++i) {
            double d = double(first[i]) - double(second[i]);
            diff += d * d;
        }
        require(diff > 1.0, "consecutive Contrabass Flute phrases should vary");
    }

    // Stereo passing-water coupling and chunk-size-invariant biome-cycle transitions in & out of Open Voyage.
    for (auto theme : {SoundTheme::Acoustic, SoundTheme::Synthesizer}) {
        auto layer = theme == SoundTheme::Acoustic ? soundClassBit(SoundClass::WaterBed)
                                                   : soundClassBit(SynthPatch::Haze);
        auto energy = [&](V2 rush) {
            SoundscapeEngine e(rate, 42);
            e.setStartupFadeSeconds(0.f);
            e.setEnvironment(1.f, 1.f, openVoyage, rush);
            e.setMix(theme, layer);
            std::vector<float> buf(2 * rate * 3);
            e.render(buf.data(), buf.size() / 2);
            std::array<double, 2> sum{};
            for (size_t i = buf.size() / 2; i < buf.size(); ++i)
                sum[i % 2] += double(buf[i]) * buf[i];
            return sum;
        };
        auto left = energy({1.f, 0.f});
        auto right = energy({0.f, 1.f});
        require(left[0] > 1.04 * right[0] && right[1] > 1.04 * left[1],
                "Open Voyage water and haze follow swimmer stereo rush");

        // Rapid & interrupted cycling across Open Voyage and contrasting habitats must stay click-free and chunk-invariant.
        SoundscapeEngine a(rate, 31), b(rate, 31);
        a.setStartupFadeSeconds(0.f);
        b.setStartupFadeSeconds(0.f);
        float prev[2]{};
        bool started = false;
        for (int biome : {openVoyage, 8, openVoyage, 0, openVoyage, 4, openVoyage, 6, 1, openVoyage}) {
            V2 rush = (biome == openVoyage || biome == silverTide) ? V2{.35f, .22f} : V2{};
            for (auto *e : {&a, &b}) {
                e->setEnvironment(1.f, .9f, biome, rush);
                e->setMix(theme, defaultSoundMask(biome, theme));
            }
            constexpr int frames = rate * 2;
            std::vector<float> whole(frames * 2), chunks(frames * 2);
            a.render(whole.data(), frames);
            for (int pos = 0; pos < frames; pos += 251)
                b.render(chunks.data() + pos * 2, std::min(251, frames - pos));
            require(whole == chunks, "Open Voyage biome cycling depends on callback chunk size");
            for (size_t i = 0; i < whole.size(); ++i) {
                require(std::isfinite(whole[i]) && std::fpclassify(whole[i]) != FP_SUBNORMAL,
                        "non-finite or subnormal sample during Open Voyage cycling");
                if (started || i >= 2)
                    require(std::abs(whole[i] - prev[i % 2]) < .09f,
                            "discontinuous sample during Open Voyage biome transition");
                prev[i % 2] = whole[i];
            }
            started = true;
        }
    }
}
void testSakura() {
    constexpr auto sakura = SoundTheme::Sakura;
    // 1) Persistence & override isolation for sakura_override.
    auto cfg = defaultTankConfig(42, 0);
    auto &mix = cfg.soundMixes;
    mix.theme = sakura;
    uint32_t deepDefault = defaultSoundMask(0, sakura);
    require((deepDefault & soundClassBit(SakuraVoice::KotoArpeggio)) != 0 &&
                (deepDefault & soundClassBit(SakuraVoice::ShakuOtsu)) != 0 &&
                (deepDefault & soundClassBit(SakuraVoice::ShakuHonkyoku)) != 0 &&
                (deepDefault & soundClassBit(SakuraVoice::Suikinkutsu)) != 0 &&
                (deepDefault & soundClassBit(SakuraVoice::ShakuDaikan)) == 0,
            "Luminous Deep Sakura defaults should emphasize Otsu, Koto and Suikinkutsu without Daikan");
    mix.active()[0].toggleBit(soundClassBit(SakuraVoice::ShakuDaikan), deepDefault);
    mix.active()[0].toggleBit(soundClassBit(SakuraVoice::OrinBell), deepDefault);
    auto saved = serializeTankConfig(cfg);
    require(saved.find("sound_theme = sakura") != std::string::npos &&
                saved.find("sakura_override = luminous_deep +shaku_daikan -orin_bell") != std::string::npos,
            "Sakura serialization missing theme or override keys");
    auto loaded = parseTankConfig(saved);
    require(loaded && loaded->soundMixes == mix, "Sakura mix round-trip failed");

    auto audible = [](const auto &audio) {
        double energy = 0;
        for (float x : audio) {
            require(std::isfinite(x) && std::abs(x) <= 1.f && std::fpclassify(x) != FP_SUBNORMAL,
                    "invalid Sakura sample");
            energy += double(x) * x;
        }
        return energy > .001;
    };

    // 2) Every Sakura voice previews cleanly even when disabled in the active mask.
    std::vector<float> audio(2 * rate * 3);
    for (size_t i = 0; i < sakuraCatalog.size(); ++i) {
        auto voice = sakuraCatalog[i].id;
        require(size_t(voice) == i, "Sakura voice enum order disagrees with catalog");
        SoundscapeEngine e(rate, 42);
        e.setStartupFadeSeconds(0.f);
        e.setEnvironment(1.f, 1.f, 0);
        e.setMix(sakura, 0);
        e.previewSakura(voice);
        e.render(audio.data(), audio.size() / 2);
        require(audible(audio) && !e.classMask(), "disabled Sakura preview failed or altered mix");
    }

    // 3) Tank interactions respect switches and preserve stereo pan.
    audio.resize(2 * rate * 2);
    for (auto cue : {SoundCue::GlassTap, SoundCue::FeedDrop, SoundCue::MedusaGong}) {
        SoundscapeEngine e(rate, 42);
        e.setStartupFadeSeconds(0.f);
        e.setEnvironment(1.f, 1.f, 0);
        e.setMix(sakura, 0);
        e.trigger(cue);
        e.render(audio.data(), audio.size() / 2);
        require(!audible(audio), "muted Sakura interaction leaked");
        auto v = cue == SoundCue::GlassTap   ? SakuraVoice::GlassTap
                 : cue == SoundCue::FeedDrop ? SakuraVoice::FeedDrop
                                             : SakuraVoice::MedusaGong;
        e.setMix(sakura, soundClassBit(v));
        e.trigger(cue, -.85f);
        e.render(audio.data(), audio.size() / 2);
        require(audible(audio), "Sakura interaction did not sound");
        double left = 0, right = 0;
        for (size_t i = 0; i < rate; i += 2) {
            left += double(audio[i]) * audio[i];
            right += double(audio[i + 1]) * audio[i + 1];
        }
        require(left > right, "Sakura interaction lost stereo pan");
    }

    // 4) Luminous Deep scheduled repertoire & crossfade between Acoustic, Synthesizer, and Sakura.
    SoundscapeEngine a(rate, 23), b(rate, 23);
    a.setStartupFadeSeconds(0.f);
    b.setStartupFadeSeconds(0.f);
    std::vector<float> whole(rate * 2), chunks(rate * 2);
    float prev[2]{};
    double deepEnergy = 0;
    for (int second = 0; second < 22; ++second) {
        auto theme = second < 12 ? sakura : (second < 17 ? SoundTheme::Synthesizer : SoundTheme::Acoustic);
        for (auto *e : {&a, &b}) {
            e->setEnvironment(1.f, 1.f, 0);
            e->setMix(theme, defaultSoundMask(0, theme));
            if (second == 4)
                e->trigger(SoundCue::FeedDrop, .2f, .9f);
        }
        a.render(whole.data(), rate);
        for (int pos = 0; pos < rate; pos += 313)
            b.render(chunks.data() + 2 * pos, std::min(313, rate - pos));
        require(whole == chunks, "Sakura score or theme transition depends on buffer boundaries");
        for (size_t i = 0; i < whole.size(); ++i) {
            require(std::isfinite(whole[i]) && std::abs(whole[i]) <= 1.f &&
                        std::fpclassify(whole[i]) != FP_SUBNORMAL,
                    "invalid sample during Sakura playback/crossfade");
            if (second > 0 || i >= 2)
                require(std::abs(whole[i] - prev[i % 2]) < .20f,
                        "discontinuous sample during Sakura playback/crossfade");
            prev[i % 2] = whole[i];
            if (second < 12)
                deepEnergy += double(whole[i]) * whole[i];
        }
    }
    require(deepEnergy > 1.0, "Luminous Deep Sakura repertoire was unexpectedly quiet");
    a.setPaused(true);
    a.render(whole.data(), rate);
    require(whole.back() == 0.f, "Sakura pause did not silence output");

    // 5) All 10 biomes render cleanly with distinct octave palettes and smooth biome morphing.
    SoundscapeEngine biomeEng(rate, 71);
    biomeEng.setStartupFadeSeconds(0.f);
    std::vector<float> biomeBuf(rate * 6 * 2);
    for (int biome = 0; biome < int(biomes.size()); ++biome) {
        uint32_t m = defaultSoundMask(biome, sakura);
        require(m & soundClassBit(SakuraVoice::Matsukaze), "every Sakura biome enables Matsukaze");
        require(bool(m & soundClassBit(SakuraVoice::MedusaGong)) == (biome == 2 || biome == 6),
                "Temple Bonsho should be enabled by default only on Sulphur Spires and Whale Fall");
        if (biome == 1 || biome == 4 || biome == 8)
            require(!(m & soundClassBit(SakuraVoice::ShakuOtsu)) && (m & soundClassBit(SakuraVoice::ShakuDaikan)),
                    "bright/arctic Sakura biomes should favor Kan/Daikan over Otsu");
        if (biome == 2 || biome == 6)
            require((m & soundClassBit(SakuraVoice::ShakuOtsu)) && !(m & soundClassBit(SakuraVoice::ShakuDaikan)) &&
                        (m & soundClassBit(SakuraVoice::TaikoPulse)),
                    "deep dark Sakura biomes should favor Otsu and Distant Taiko");
        biomeEng.setEnvironment(1.f, 1.f, biome);
        biomeEng.setMix(sakura, m);
        biomeEng.render(biomeBuf.data(), size_t(rate) * 6);
        require(audible(biomeBuf), "Sakura biome produced silent or invalid audio");
    }
}

void testSakuraPhrasing() {
    constexpr auto theme = SoundTheme::Sakura;
    constexpr auto melody = soundClassBit(SakuraVoice::KotoMelody);
    constexpr auto flute = soundClassBit(SakuraVoice::ShakuKan);
    constexpr auto drops = soundClassBit(SakuraVoice::Suikinkutsu);
    // Reef seed 42 starts with a call at 2.9 s and a reply at 6.75 s.
    // The first automatic detail falls due while the flute is finishing.
    auto prepare = [&](SoundscapeEngine &engine, uint32_t mask) {
        engine.setStartupFadeSeconds(0.f);
        engine.setEnvironment(1.f, 1.f, 4);
        engine.setMix(theme, mask);
    };
    auto energy = [](const auto &samples) {
        double sum = 0;
        for (float x : samples)
            sum += double(x) * x;
        return sum;
    };
    SoundscapeEngine pair(rate, 42), garden(rate, 42), cancelled(rate, 42);
    prepare(pair, melody | flute);
    prepare(garden, melody | flute | drops);
    prepare(cancelled, melody | flute);
    std::vector<float> plain(2 * rate), detailed(2 * rate), stopped(2 * rate);
    bool heardDetail = false;
    for (int second = 0; second < 17; ++second) {
        pair.render(plain.data(), rate);
        garden.render(detailed.data(), rate);
        if (second < 13)
            require(plain == detailed, "automatic detail interrupted a Sakura exchange");
        else
            heardDetail |= plain != detailed;

        if (second == 6)
            cancelled.setMix(theme, flute);
        if (second < 8) {
            cancelled.render(stopped.data(), rate);
            if (second < 6)
                require(plain == stopped, "seeded Sakura call changed before muting");
            if (second == 7)
                require(energy(plain) > .1 && energy(stopped) < .1 * energy(plain),
                        "muting the Sakura call should cancel its pending answer");
        }
    }
    require(heardDetail, "deferred Sakura detail never entered the rest");

    SoundscapeEngine accents(rate, 42);
    prepare(accents, drops);
    double detailEnergy = 0;
    for (int second = 0; second < 14; ++second) {
        accents.render(plain.data(), rate);
        detailEnergy += energy(plain);
    }
    require(detailEnergy > .1, "Sakura accents should play without a lead instrument");
}
} // namespace

int main() {
    try {
        testMixes();
        testDefaultUpdates();
        testSilverTide();
        testInteractions();
        testAuditions();
        testReefPhrases();
        testWindChimes();
        testCalls();
        testTransitions();
        testSynthMixes();
        testSynthVoices();
        testThemeTransitions();
        testSynthFeedInMix();
        testSynthColour();
        testRingBuffer();
        testDenormals();
        testVolumeLinearity();
        testGlassArmonica();
        testOpenVoyage();
        testSakura();
        testSakuraPhrasing();
    } catch (const std::exception &e) {
        std::cerr << "Audio test failed: " << e.what() << '\n';
        return 1;
    }
}
