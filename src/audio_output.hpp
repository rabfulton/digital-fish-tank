#pragma once
#include "audio.hpp"
#include <cstdint>
#include <memory>
namespace tank {
class AudioOutput {
  public:
    AudioOutput() = default;
    ~AudioOutput();
    AudioOutput(const AudioOutput &) = delete;
    AudioOutput &operator=(const AudioOutput &) = delete;
    bool start(uint32_t seed = 42);
    void stop();
    bool active() const { return deviceId != 0; }
    SoundscapeEngine *engine() { return synth.get(); }

  private:
    uint32_t deviceId = 0;
    std::unique_ptr<SoundscapeEngine> synth;
    static void callback(void *userdata, uint8_t *stream, int len);
};
} // namespace tank
