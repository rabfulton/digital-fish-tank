#include "audio_output.hpp"
#include <SDL.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
namespace tank {
namespace {
int64_t steadyMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch()).count();
}
void atomicUpdateMin(std::atomic<uint32_t> &target, uint32_t value) {
    uint32_t cur = target.load(std::memory_order_relaxed);
    while (value < cur && !target.compare_exchange_weak(cur, value, std::memory_order_relaxed)) {
    }
}
void atomicUpdateMax(std::atomic<uint32_t> &target, uint32_t value) {
    uint32_t cur = target.load(std::memory_order_relaxed);
    while (value > cur && !target.compare_exchange_weak(cur, value, std::memory_order_relaxed)) {
    }
}
} // namespace
void AudioOutput::resetDiagCounters() {
    diagCbCount.store(0, std::memory_order_relaxed);
    diagCbUnderruns.store(0, std::memory_order_relaxed);
    diagCbGapSumUs.store(0, std::memory_order_relaxed);
    diagCbGapMinUs.store(UINT32_MAX, std::memory_order_relaxed);
    diagCbGapMaxUs.store(0, std::memory_order_relaxed);
    diagCbMaxUs.store(0, std::memory_order_relaxed);
    diagRingMinFrames.store(UINT32_MAX, std::memory_order_relaxed);
    diagProdChunks.store(0, std::memory_order_relaxed);
    diagRenderSumUs.store(0, std::memory_order_relaxed);
    diagRenderMaxUs.store(0, std::memory_order_relaxed);
    diagProdGapMaxUs.store(0, std::memory_order_relaxed);
    diagPcmPeakMilli.store(0, std::memory_order_relaxed);
    diagPcmDeltaMilli.store(0, std::memory_order_relaxed);
    diagNonFinite.store(0, std::memory_order_relaxed);
}
void AudioOutput::drainDiagnostics(std::vector<AudioDiagEvent> &out) {
    cbDiagQueue.drain(out);
    prodDiagQueue.drain(out);
    if (out.size() > 1)
        std::stable_sort(out.begin(), out.end(),
                         [](const AudioDiagEvent &x, const AudioDiagEvent &y) { return x.timeSec < y.timeSec; });
}
AudioDiagSummary AudioOutput::takeDiagSummary() {
    AudioDiagSummary s{};
    s.cbCount = diagCbCount.exchange(0, std::memory_order_relaxed);
    s.underruns = diagCbUnderruns.exchange(0, std::memory_order_relaxed);
    uint64_t gapSumUs = diagCbGapSumUs.exchange(0, std::memory_order_relaxed);
    uint32_t gapMinUs = diagCbGapMinUs.exchange(UINT32_MAX, std::memory_order_relaxed);
    uint32_t gapMaxUs = diagCbGapMaxUs.exchange(0, std::memory_order_relaxed);
    s.cbMaxUs = diagCbMaxUs.exchange(0, std::memory_order_relaxed);
    uint32_t ringMin = diagRingMinFrames.exchange(UINT32_MAX, std::memory_order_relaxed);
    s.ringMinFrames = ringMin == UINT32_MAX ? uint32_t(ring.availableRead()) : ringMin;
    s.ringCapFrames = uint32_t(ring.capacity());
    s.cbExpectedMs = rateHz > 0 ? float(deviceFrames) * 1000.f / float(rateHz) : 0.f;
    if (s.cbCount > 0 && gapMinUs != UINT32_MAX) {
        s.cbGapMinMs = float(gapMinUs) * .001f;
        s.cbGapAvgMs = float(double(gapSumUs) / double(std::max<uint64_t>(1, s.cbCount))) * .001f;
        s.cbGapMaxMs = float(gapMaxUs) * .001f;
    }
    s.prodChunks = diagProdChunks.exchange(0, std::memory_order_relaxed);
    uint64_t renderSum = diagRenderSumUs.exchange(0, std::memory_order_relaxed);
    s.renderAvgUs = s.prodChunks > 0 ? float(double(renderSum) / double(s.prodChunks)) : 0.f;
    s.renderMaxUs = diagRenderMaxUs.exchange(0, std::memory_order_relaxed);
    s.prodGapMaxMs = float(diagProdGapMaxUs.exchange(0, std::memory_order_relaxed)) * .001f;
    s.pcmPeak = float(diagPcmPeakMilli.exchange(0, std::memory_order_relaxed)) * .001f;
    s.pcmMaxDelta = float(diagPcmDeltaMilli.exchange(0, std::memory_order_relaxed)) * .001f;
    s.nonFiniteSamples = diagNonFinite.exchange(0, std::memory_order_relaxed);
    s.droppedEvents = cbDiagQueue.dropped.exchange(0, std::memory_order_relaxed) +
                      prodDiagQueue.dropped.exchange(0, std::memory_order_relaxed);
    return s;
}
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
    self->lastCallbackMs.store(steadyMs(), std::memory_order_relaxed);
    const bool diag = self->diagEnabled.load(std::memory_order_relaxed);
    std::chrono::steady_clock::time_point t0{};
    uint32_t ringBefore = 0;
    float gapMs = 0.f;
    bool haveGap = false;
    if (diag) {
        t0 = std::chrono::steady_clock::now();
        ringBefore = uint32_t(self->ring.availableRead());
        atomicUpdateMin(self->diagRingMinFrames, ringBefore);
        if (self->hasPrevCb) {
            uint32_t gapUs =
                uint32_t(std::clamp<int64_t>(std::chrono::duration_cast<std::chrono::microseconds>(t0 - self->lastCbTime).count(),
                                             0, INT32_MAX));
            self->diagCbGapSumUs.fetch_add(gapUs, std::memory_order_relaxed);
            atomicUpdateMin(self->diagCbGapMinUs, gapUs);
            atomicUpdateMax(self->diagCbGapMaxUs, gapUs);
            gapMs = float(gapUs) * .001f;
            haveGap = true;
        }
        self->lastCbTime = t0;
        self->hasPrevCb = true;
        self->diagCbCount.fetch_add(1, std::memory_order_relaxed);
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
        if (diag) {
            self->diagCbUnderruns.fetch_add(1, std::memory_order_relaxed);
            double sec = std::chrono::duration<double>(t0 - self->startTime).count();
            self->cbDiagQueue.push(
                {AudioDiagKind::Underrun, sec, gapMs,
                 float(self->diagLastRenderUs.load(std::memory_order_relaxed)),
                 float(self->diagLastProdGapUs.load(std::memory_order_relaxed)) * .001f, uint32_t(got),
                 uint32_t(frames)});
        }
    }
    if (diag) {
        auto t1 = std::chrono::steady_clock::now();
        uint32_t cbUs = uint32_t(
            std::clamp<int64_t>(std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count(), 0, INT32_MAX));
        atomicUpdateMax(self->diagCbMaxUs, cbUs);
        double sec = std::chrono::duration<double>(t0 - self->startTime).count();
        float expectedMs = self->rateHz > 0 ? float(frames) * 1000.f / float(self->rateHz) : 0.f;
        if (haveGap && (gapMs > expectedMs * 1.65f || gapMs > expectedMs + 15.f || gapMs < expectedMs * .25f)) {
            self->cbDiagQueue.push({AudioDiagKind::CallbackJitter, sec, gapMs, expectedMs, float(cbUs), ringBefore,
                                    uint32_t(self->ring.availableRead())});
        }
        if (cbUs > 2000u) {
            self->cbDiagQueue.push(
                {AudioDiagKind::CallbackSlow, sec, float(cbUs), gapMs, expectedMs, uint32_t(frames), ringBefore});
        }
    }
}
void AudioOutput::producerLoop() {
    ScopedFlushDenormals flushDenormals;
    std::array<float, renderChunkFrames * 2> scratch{};
    auto lastWake = std::chrono::steady_clock::now();
    bool slept = false;
    while (!stopping.load(std::memory_order_relaxed)) {
        const bool diag = diagEnabled.load(std::memory_order_relaxed);
        if (diag && slept) {
            auto now = std::chrono::steady_clock::now();
            uint32_t gapUs = uint32_t(std::clamp<int64_t>(
                std::chrono::duration_cast<std::chrono::microseconds>(now - lastWake).count(), 0, INT32_MAX));
            diagLastProdGapUs.store(gapUs, std::memory_order_relaxed);
            atomicUpdateMax(diagProdGapMaxUs, gapUs);
            float gapMs = float(gapUs) * .001f;
            if (gapMs > float(sleepMs) + 25.f) {
                double sec = std::chrono::duration<double>(now - startTime).count();
                prodDiagQueue.push({AudioDiagKind::ProducerStall, sec, gapMs, float(sleepMs), 0.f,
                                    uint32_t(ring.availableRead()), uint32_t(targetFrames)});
            }
            slept = false;
        }
        if (ring.availableRead() < targetFrames && ring.availableWrite() >= renderChunkFrames) {
            std::chrono::steady_clock::time_point r0{};
            if (diag)
                r0 = std::chrono::steady_clock::now();
            synth->render(scratch.data(), renderChunkFrames);
            if (diag) {
                auto r1 = std::chrono::steady_clock::now();
                uint32_t renderUs = uint32_t(std::clamp<int64_t>(
                    std::chrono::duration_cast<std::chrono::microseconds>(r1 - r0).count(), 0, INT32_MAX));
                diagProdChunks.fetch_add(1, std::memory_order_relaxed);
                diagRenderSumUs.fetch_add(renderUs, std::memory_order_relaxed);
                diagLastRenderUs.store(renderUs, std::memory_order_relaxed);
                atomicUpdateMax(diagRenderMaxUs, renderUs);
                float peak = 0.f, maxDelta = 0.f;
                uint32_t nonFinite = 0;
                float pL = prevSampleL, pR = prevSampleR;
                for (size_t i = 0; i < renderChunkFrames; ++i) {
                    float l = scratch[i * 2];
                    float r = scratch[i * 2 + 1];
                    if (!std::isfinite(l) || !std::isfinite(r)) {
                        ++nonFinite;
                        l = 0.f;
                        r = 0.f;
                    }
                    peak = std::max({peak, std::abs(l), std::abs(r)});
                    maxDelta = std::max({maxDelta, std::abs(l - pL), std::abs(r - pR)});
                    pL = l;
                    pR = r;
                }
                prevSampleL = pL;
                prevSampleR = pR;
                atomicUpdateMax(diagPcmPeakMilli, uint32_t(std::min(9999.f, peak * 1000.f)));
                atomicUpdateMax(diagPcmDeltaMilli, uint32_t(std::min(9999.f, maxDelta * 1000.f)));
                double sec = std::chrono::duration<double>(r1 - startTime).count();
                float chunkMs = rateHz > 0 ? float(renderChunkFrames) * 1000.f / float(rateHz) : 10.67f;
                if (renderUs > 6000u) {
                    prodDiagQueue.push({AudioDiagKind::RenderSlow, sec, float(renderUs), chunkMs, 0.f,
                                        uint32_t(ring.availableRead()), uint32_t(targetFrames)});
                }
                if (nonFinite > 0) {
                    diagNonFinite.fetch_add(nonFinite, std::memory_order_relaxed);
                    prodDiagQueue.push({AudioDiagKind::PcmNonFinite, sec, peak, maxDelta, float(renderUs), nonFinite,
                                        uint32_t(renderChunkFrames)});
                } else if (maxDelta > .22f) {
                    prodDiagQueue.push({AudioDiagKind::PcmDiscontinuity, sec, maxDelta, peak, float(renderUs),
                                        uint32_t(ring.availableRead()), uint32_t(renderChunkFrames)});
                }
            }
            ring.write(scratch.data(), renderChunkFrames);
            continue;
        }
        if (diag) {
            lastWake = std::chrono::steady_clock::now();
            slept = true;
        }
        std::unique_lock lock(stopMutex);
        stopCv.wait_for(lock, std::chrono::milliseconds(sleepMs),
                        [&] { return stopping.load(std::memory_order_relaxed); });
    }
}
void AudioOutput::connect(uint32_t seed, std::function<void(SoundscapeEngine &)> configure) {
    if (connecting())
        return;
    // SDL subsystem setup belongs on the main thread. Open/close can wait
    // for the sound server, particularly during an output-device change.
    if (!(SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        std::promise<std::string> failure;
        opening = failure.get_future();
        failure.set_value(SDL_GetError());
        return;
    }
    opening = std::async(std::launch::async, [this, seed, configure = std::move(configure)] {
        return start(seed, configure) ? std::string{} : std::string(SDL_GetError());
    });
}
bool AudioOutput::pollConnection(std::string &error) {
    if (!connecting() || opening.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return false;
    error = opening.get();
    return true;
}
bool AudioOutput::start(uint32_t seed, const std::function<void(SoundscapeEngine &)> &configure) {
    stop();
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

    const char *drv = SDL_GetCurrentAudioDriver();
    audioDriver = drv ? drv : "unknown";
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
    startTime = std::chrono::steady_clock::now();
    hasPrevCb = false;
    prevSampleL = 0.f;
    prevSampleR = 0.f;
    cbDiagQueue.reset();
    prodDiagQueue.reset();
    resetDiagCounters();
    diagLastRenderUs.store(0, std::memory_order_relaxed);
    diagLastProdGapUs.store(0, std::memory_order_relaxed);

    // Pre-fill the ring buffer before unpausing playback so frame 0 starts with full headroom.
    std::array<float, renderChunkFrames * 2> scratch{};
    while (ring.availableRead() < targetFrames && ring.availableWrite() >= renderChunkFrames) {
        synth->render(scratch.data(), renderChunkFrames);
        prevSampleL = scratch[(renderChunkFrames - 1) * 2];
        prevSampleR = scratch[(renderChunkFrames - 1) * 2 + 1];
        ring.write(scratch.data(), renderChunkFrames);
    }

    producerThread = std::thread(&AudioOutput::producerLoop, this);
    lastCallbackMs.store(steadyMs(), std::memory_order_relaxed);
    SDL_PauseAudioDevice(deviceId, 0);
    return true;
}
bool AudioOutput::deviceLost() const {
    // Avoid taking SDL device locks in the frame loop. Device-removed
    // events normally arrive first. A stalled callback is the fallback.
    return active() && steadyMs() - lastCallbackMs.load(std::memory_order_relaxed) > 2000;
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
    if (connecting())
        opening.wait();
    stop();
}
} // namespace tank
