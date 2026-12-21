#pragma once
#include "audio.hpp"
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
namespace tank {
enum class AudioDiagKind : uint8_t {
    Underrun,
    CallbackJitter,
    CallbackSlow,
    RenderSlow,
    ProducerStall,
    PcmDiscontinuity,
    PcmNonFinite,
};
struct AudioDiagEvent {
    AudioDiagKind kind{};
    double timeSec{};
    float a{}, b{}, c{};
    uint32_t u0{}, u1{};
};
struct AudioDiagSummary {
    uint64_t cbCount{}, underruns{};
    float cbGapMinMs{}, cbGapAvgMs{}, cbGapMaxMs{}, cbExpectedMs{};
    uint32_t cbMaxUs{};
    uint32_t ringMinFrames{}, ringCapFrames{};
    uint64_t prodChunks{};
    float renderAvgUs{};
    uint32_t renderMaxUs{};
    float prodGapMaxMs{};
    float pcmPeak{}, pcmMaxDelta{};
    uint64_t nonFiniteSamples{};
    uint64_t droppedEvents{};
};
class AudioOutput {
  public:
    AudioOutput() = default;
    ~AudioOutput();
    AudioOutput(const AudioOutput &) = delete;
    AudioOutput &operator=(const AudioOutput &) = delete;
    // Only the main thread requests and polls opens. While connecting, the
    // worker has exclusive access to the device, synthesizer and ring.
    void connect(uint32_t seed, std::function<void(SoundscapeEngine &)> configure);
    bool connecting() const { return opening.valid(); }
    bool pollConnection(std::string &error);
    void setDiagnosticsEnabled(bool enabled) { diagEnabled.store(enabled, std::memory_order_relaxed); }
    bool diagnosticsEnabled() const { return diagEnabled.load(std::memory_order_relaxed); }
    void drainDiagnostics(std::vector<AudioDiagEvent> &out);
    AudioDiagSummary takeDiagSummary();
    bool active() const { return !connecting() && deviceId != 0; }
    uint32_t device() const { return deviceId; }
    bool deviceLost() const;
    SoundscapeEngine *engine() { return active() ? synth.get() : nullptr; }
    int sampleRate() const { return rateHz; }
    size_t bufferFrames() const { return targetFrames; }
    size_t deviceBufferFrames() const { return deviceFrames; }
    size_t ringCapacityFrames() const { return ring.capacity(); }
    size_t ringAvailableFrames() const { return ring.availableRead(); }
    int producerSleepMs() const { return sleepMs; }
    const std::string &driverName() const { return audioDriver; }
    uint64_t underruns() const { return underrunCount.load(std::memory_order_relaxed); }

  private:
    template <size_t Capacity> struct DiagQueue {
        static_assert((Capacity & (Capacity - 1)) == 0);
        std::array<AudioDiagEvent, Capacity> items{};
        alignas(64) std::atomic<size_t> head{0};
        alignas(64) std::atomic<size_t> tail{0};
        std::atomic<uint64_t> dropped{0};
        void reset() {
            head.store(0, std::memory_order_relaxed);
            tail.store(0, std::memory_order_relaxed);
            dropped.store(0, std::memory_order_relaxed);
        }
        void push(const AudioDiagEvent &ev) {
            size_t h = head.load(std::memory_order_relaxed);
            size_t t = tail.load(std::memory_order_acquire);
            if (h - t >= Capacity) {
                dropped.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            items[h & (Capacity - 1)] = ev;
            head.store(h + 1, std::memory_order_release);
        }
        void drain(std::vector<AudioDiagEvent> &out) {
            size_t t = tail.load(std::memory_order_relaxed);
            size_t h = head.load(std::memory_order_acquire);
            while (t < h) {
                out.push_back(items[t & (Capacity - 1)]);
                ++t;
            }
            tail.store(t, std::memory_order_release);
        }
    };
    static constexpr size_t renderChunkFrames = 512;
    uint32_t deviceId = 0;
    int rateHz = 48000;
    size_t deviceFrames = 0;
    size_t targetFrames = 0;
    int sleepMs = 8;
    bool recoverFadeIn = false;
    std::string audioDriver;
    std::unique_ptr<SoundscapeEngine> synth;
    AudioRingBuffer ring;
    std::mutex stopMutex;
    std::condition_variable stopCv;
    std::atomic<bool> stopping{false};
    std::atomic<uint64_t> underrunCount{0};
    std::atomic<bool> diagEnabled{false};
    std::chrono::steady_clock::time_point startTime{};
    std::chrono::steady_clock::time_point lastCbTime{};
    bool hasPrevCb = false;
    float prevSampleL = 0.f, prevSampleR = 0.f;
    DiagQueue<128> cbDiagQueue;
    DiagQueue<128> prodDiagQueue;
    std::atomic<uint64_t> diagCbCount{0};
    std::atomic<uint64_t> diagCbUnderruns{0};
    std::atomic<uint64_t> diagCbGapSumUs{0};
    std::atomic<uint32_t> diagCbGapMinUs{UINT32_MAX};
    std::atomic<uint32_t> diagCbGapMaxUs{0};
    std::atomic<uint32_t> diagCbMaxUs{0};
    std::atomic<uint32_t> diagRingMinFrames{UINT32_MAX};
    std::atomic<uint64_t> diagProdChunks{0};
    std::atomic<uint64_t> diagRenderSumUs{0};
    std::atomic<uint32_t> diagRenderMaxUs{0};
    std::atomic<uint32_t> diagLastRenderUs{0};
    std::atomic<uint32_t> diagProdGapMaxUs{0};
    std::atomic<uint32_t> diagLastProdGapUs{0};
    std::atomic<uint32_t> diagPcmPeakMilli{0};
    std::atomic<uint32_t> diagPcmDeltaMilli{0};
    std::atomic<uint64_t> diagNonFinite{0};
    std::thread producerThread;
    std::future<std::string> opening;
    std::atomic<int64_t> lastCallbackMs{0};
    bool start(uint32_t seed, const std::function<void(SoundscapeEngine &)> &configure);
    void stop();
    void resetDiagCounters();
    void producerLoop();
    static void callback(void *userdata, uint8_t *stream, int len);
};
} // namespace tank
