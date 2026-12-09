#pragma once
#include <cstdint>
struct SDL_Window;
namespace tank {
class X11Desktop {
  public:
    void attach(SDL_Window *window);
    void update();

  private:
    SDL_Window *window{};
    uint32_t lastCheck{};
    int width{}, height{};
};
} // namespace tank
