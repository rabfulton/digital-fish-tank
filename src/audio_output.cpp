#include "audio_output.hpp"
#include <SDL.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
namespace tank {
void AudioOutput::callback(void *userdata, uint8_t *stream, int len) {
    if (len <= 0)
        return;
    auto *self = static_cast<AudioOutput *>(userdata);
    auto *out = reinterpret_cast<float *>(stream);
    const size_t frames = size_t(len) / (2 * sizeof(float));
    if (!self || frames == 0) {
        std::memset(stream, 0, size_t(len));
        return;
    }
    const size_t got = self->ring.read(out, frames);
    if (self->recoverFadeIn && got > 0) {
        // Matching fade-in when audio resumes after an underrun prevents a click on recovery.
        const size_t fade = std::min(got, size_t(32));
        for (size_t i = 0; i < fade; ++i) {
            const float gain = float(i + 1) / float(fade);
            const size_t idx = i * 2;
            out[idx] *= gain;
            out[idx + 1] *= gain;
        }
        self->recoverFadeIn = false;
    }
    if (got < frames) {
        self->underrunCount.fetch_add(1, std::memory_order_relaxed);
        self->recoverFadeIn = true;
        // Short ramp-down on the final available frames avoids a step click on underrun.
        const size_t fade = std::min(got, size_t(32));
        for (size_t i = 0; i < fade; ++i) {
            const float gain = float(fade - 1 - i) / float(fade);
            const size_t idx = (got - fade + i) * 2;
            out[idx] *= gain;
            out[idx + 1] *= gain;
        }
        std::memset(out + got * 2, 0, (frames - got) * 2 * sizeof(float));
    }
}
void AudioOutput::producerLoop() {
    ScopedFlushDenormals flushDenormals;
    std::array<float, renderChunkFrames * 2> scratch{};
    while (!stopping.load(std::memory_order_relaxed)) {
        if (ring.availableRead() < targetFrames && ring.availableWrite() >= renderChunkFrames) {
            synth->render(scratch.data(), renderChunkFrames);
            ring.write(scratch.data(), renderChunkFrames);
            continue;
        }
        std::unique_lock lock(stopMutex);
        stopCv.wait_for(lock, std::chrono::milliseconds(sleepMs),
                        [&] { return stopping.load(std::memory_order_relaxed); });
    }
}
bool AudioOutput::start(uint32_t seed, const std::function<void(SoundscapeEngine &)> &configure) {
    stop();
    if (!(SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO)) {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0)
            return false;
    }
    SDL_AudioSpec desired{}, obtained{};
    desired.freq = 48000;
    desired.format = AUDIO_F32SYS;
    desired.channels = 2;
    desired.samples = 2048;
    desired.callback = &AudioOutput::callback;
    desired.userdata = this;
    deviceId = SDL_OpenAudioDevice(
        nullptr, 0, &desired, &obtained,
        SDL_AUDIO_ALLOW_FREQUENCY_CHANGE | SDL_AUDIO_ALLOW_SAMPLES_CHANGE);
    if (deviceId == 0)
        return false;

    rateHz = obtained.freq > 0 ? obtained.freq : 48000;
    deviceFrames = obtained.samples > 0 ? size_t(obtained.samples) : size_t(2048);
    // Keep ~80 ms of pre-rendered audio in the ring buffer (and at least two device callbacks).
    const size_t target80ms = size_t(std::ceil(double(rateHz) * 0.080));
    targetFrames = std::max(target80ms, deviceFrames * 2);
    sleepMs = std::clamp(int((targetFrames * 1000) / (size_t(rateHz) * 10)), 4, 8);

    synth = std::make_unique<SoundscapeEngine>(float(rateHz), seed);
    if (configure)
        configure(*synth);
    ring.reset(targetFrames + renderChunkFrames);
    underrunCount.store(0, std::memory_order_relaxed);
    recoverFadeIn = false;
    stopping.store(false, std::memory_order_relaxed);

    // Pre-fill the ring buffer before unpausing playback so frame 0 starts with full headroom.
    std::array<float, renderChunkFrames * 2> scratch{};
    while (ring.availableRead() < targetFrames && ring.availableWrite() >= renderChunkFrames) {
        synth->render(scratch.data(), renderChunkFrames);
        ring.write(scratch.data(), renderChunkFrames);
    }

    producerThread = std::thread(&AudioOutput::producerLoop, this);
    SDL_PauseAudioDevice(deviceId, 0);
    return true;
}
bool AudioOutput::deviceLost() const {
    return deviceId != 0 && SDL_GetAudioDeviceStatus(deviceId) == SDL_AUDIO_STOPPED;
}
void AudioOutput::stop() {
    if (deviceId != 0) {
        // SDL_CloseAudioDevice joins the SDL callback thread before returning.
        SDL_CloseAudioDevice(deviceId);
        deviceId = 0;
    }
    if (producerThread.joinable()) {
        {
            std::lock_guard lock(stopMutex);
            stopping.store(true, std::memory_order_relaxed);
        }
        stopCv.notify_one();
        producerThread.join();
    }
    stopping.store(false, std::memory_order_relaxed);
    ring.clear();
    synth.reset();
    deviceFrames = 0;
    targetFrames = 0;
    recoverFadeIn = false;
}
AudioOutput::~AudioOutput() {
    stop();
}
} // namespace tank
