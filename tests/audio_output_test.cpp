#include "audio_output.hpp"
#include <SDL.h>
#include <iostream>

using namespace std::chrono_literals;

static bool testDevice() {
    tank::AudioOutput audio;
    std::string error;
    // Hold setup on the worker so the test can exercise the same UI queries
    // that happen while the default output is being opened or replaced.
    for (int attempt = 0; attempt < 2; ++attempt) {
        std::promise<void> entered, release;
        auto ready = entered.get_future();
        auto resume = release.get_future();
        audio.connect(42, [&](tank::SoundscapeEngine &) {
            entered.set_value();
            resume.wait_for(3s);
        });
        bool waiting = ready.wait_for(2s) == std::future_status::ready && audio.connecting() &&
                       !audio.active() && !audio.engine() && !audio.deviceLost() &&
                       !audio.pollConnection(error);
        release.set_value();
        auto deadline = std::chrono::steady_clock::now() + 3s;
        while (!audio.pollConnection(error) && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(1ms);
        if (!waiting || !audio.active() || !audio.engine() || !error.empty()) {
            std::cerr << "Device failed on attempt " << attempt << " " << error << '\n';
            return false;
        }
    }
    return true;
}

int main() {
    if (SDL_Init(SDL_INIT_TIMER) != 0)
        return 1;
    bool ok = testDevice();
    SDL_Quit();
    return ok ? 0 : 1;
}
