#include "audio_output.hpp"
#include <SDL.h>
#include <cstring>
namespace tank {
void AudioOutput::callback(void *userdata, uint8_t *stream, int len) {
    auto *engine = static_cast<SoundscapeEngine *>(userdata);
    auto *out = reinterpret_cast<float *>(stream);
    size_t frames = size_t(len) / (2 * sizeof(float));
    if (engine && frames > 0)
        engine->render(out, frames);
    else if (len > 0)
        std::memset(stream, 0, size_t(len));
}
bool AudioOutput::start(uint32_t seed) {
    stop();
    if (!(SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO)) {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0)
            return false;
    }
    SDL_AudioSpec desired{}, obtained{};
    desired.freq = 48000;
    desired.format = AUDIO_F32SYS;
    desired.channels = 2;
    desired.samples = 1024;
    desired.callback = &AudioOutput::callback;
    synth = std::make_unique<SoundscapeEngine>(48000.f, seed);
    desired.userdata = synth.get();
    deviceId = SDL_OpenAudioDevice(nullptr, 0, &desired, &obtained, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
    if (deviceId == 0) {
        synth.reset();
        return false;
    }
    if (obtained.freq > 0 && std::abs(obtained.freq - 48000) > 10) {
        SDL_CloseAudioDevice(deviceId);
        synth = std::make_unique<SoundscapeEngine>(float(obtained.freq), seed);
        desired.freq = obtained.freq;
        desired.userdata = synth.get();
        deviceId = SDL_OpenAudioDevice(nullptr, 0, &desired, &obtained, 0);
        if (deviceId == 0) {
            synth.reset();
            return false;
        }
    }
    SDL_PauseAudioDevice(deviceId, 0);
    return true;
}
void AudioOutput::stop() {
    if (deviceId != 0) {
        SDL_CloseAudioDevice(deviceId);
        deviceId = 0;
    }
    synth.reset();
}
AudioOutput::~AudioOutput() {
    stop();
}
} // namespace tank
