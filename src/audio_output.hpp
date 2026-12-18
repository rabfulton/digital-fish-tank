#pragma once
#include "audio.hpp"
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
namespace tank {
class AudioOutput {
  public:
    AudioOutput() = default;
    ~AudioOutput();
    AudioOutput(const AudioOutput &) = delete;
    AudioOutput &operator=(const AudioOutput &) = delete;
    bool start(uint32_t seed = 42, const std::function<void(SoundscapeEngine &)> &configure = {});
    void stop();
    bool active() const { return deviceId != 0; }
    uint32_t device() const { return deviceId; }
    bool deviceLost() const;
    SoundscapeEngine *engine() { return synth.get(); }
    int sampleRate() const { return rateHz; }
    size_t bufferFrames() const { return targetFrames; }
    size_t deviceBufferFrames() const { return deviceFrames; }
    uint64_t underruns() const { return underrunCount.load(std::memory_order_relaxed); }

  private:
    static constexpr size_t renderChunkFrames = 512;
    uint32_t deviceId = 0;
    int rateHz = 48000;
    size_t deviceFrames = 0;
    size_t targetFrames = 0;
    int sleepMs = 8;
    bool recoverFadeIn = false;
    std::unique_ptr<SoundscapeEngine> synth;
    AudioRingBuffer ring;
    std::mutex stopMutex;
    std::condition_variable stopCv;
    std::atomic<bool> stopping{false};
    std::atomic<uint64_t> underrunCount{0};
    std::thread producerThread;
    void producerLoop();
    static void callback(void *userdata, uint8_t *stream, int len);
};
} // namespace tank
