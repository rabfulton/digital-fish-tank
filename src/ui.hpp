#pragma once
#include "renderer.hpp"
#include <array>
namespace tank {
enum class UiAction {
    None,
    Beauty,
    Density,
    Regulation,
    Currents,
    Pause,
    Slower,
    Faster,
    Reset,
    Hide,
    NextPalette,
    PreviousPalette
};
struct UiState {
    int mode{}, palette{}, selected = -1;
    bool paused{}, currents{}, help = false;
    float speed = 1, fps{};
    std::string device;
    std::string notice;
};
class UI {
  public:
    Atlas atlas;
    Mesh mesh;
    void initialize();
    void build(const Simulation &sim, const Camera &camera, const UiState &state);
    UiAction hit(float x, float y) const;

  private:
    struct Glyph {
        float x, y, w, h, advance;
    };
    struct Font {
        std::array<Glyph, 95> glyphs{};
        float height{};
    };
    struct Button {
        float x, y, w, h;
        UiAction action;
    };
    std::array<Font, 3> fonts;
    std::vector<Button> buttons;
    float scale = 1;
    void text(const std::string &s, float x, float y, float size, Color c, int font = 0, float spacing = 0);
    void button(float x, float y, float w, const char *label, UiAction action, bool active = false);
};
void preview(const std::string &path, const Mesh &world, const Mesh &ui, const Atlas &atlas,
             const RenderSettings &settings);
} // namespace tank
