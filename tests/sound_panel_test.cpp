#include "ui.hpp"
#include <iostream>
#include <stdexcept>

using namespace tank;
namespace {
void require(bool value, const char *reason) {
    if (!value)
        throw std::runtime_error(reason);
}

struct Visible {
    uint32_t previews{}, toggles{}, themes{};
    int trackX{}, trackY{};
    float grab{};
};

// Sample the actual hit regions, including the clipped ends of both columns.
Visible inspect(UI &ui, const Camera &camera) {
    Visible v;
    for (int y = 0; y < camera.height; y += 7)
        for (int x = 0; x < camera.width; x += 7) {
            auto hit = ui.hit(x, y);
            switch (hit.action) {
            case UiAction::SetSoundTheme:
                v.themes |= 1u << hit.index;
                break;
            case UiAction::PreviewSoundClass:
                v.previews |= 1u << hit.index;
                break;
            case UiAction::ToggleSoundClass:
                v.toggles |= 1u << hit.index;
                break;
            case UiAction::ScrollSounds:
                if (!v.trackX) {
                    v.trackX = x;
                    v.trackY = y;
                    v.grab = hit.value;
                }
                break;
            default:
                break;
            }
        }
    require(v.themes == 3 && v.previews && v.previews == v.toggles, "missing panel controls");
    return v;
}

void checkPanel() {
    Simulation sim;
    UI ui;
    ui.initialize();
    UiState state;
    state.acoustics = true;
    Camera camera;
    for (int width : {960, 1440}) {
        camera.width = width;
        camera.height = width * 5 / 8;
        state.gfx.uiScale = width == 960 ? 1.3f : 1.f;
        for (auto theme : {SoundTheme::Acoustic, SoundTheme::Synthesizer}) {
            state.soundMixes.theme = theme;
            auto build = [&] {
                ui.build(sim, camera, state);
                return inspect(ui, camera);
            };
            auto top = build();
            require((top.toggles & 1u) && top.trackX, "theme switch should start at the top");
            ui.dragSoundScroll(camera.height, top.grab);
            auto end = build();
            require(!(end.toggles & 1u), "drag failed to hide first row");
            ui.scrollSounds(-100);
            require(build().toggles == top.toggles, "wheel did not clamp at top");
            ui.scrollSounds(.25f);
            ui.scrollSounds(.75f);
            auto row = build();
            require(!(row.toggles & 1u) && (row.toggles & 2u), "fractional wheel movement");
            uint32_t reached = top.toggles | row.toggles;
            for (int i = 0; i < 10 && row.toggles != end.toggles; ++i) {
                ui.pageSounds(1);
                row = build();
                reached |= row.toggles;
            }
            require(reached == allSounds(theme) && row.toggles == end.toggles, "inaccessible sounds");
            require(ui.hit(top.trackX, top.trackY).action == UiAction::ScrollSounds, "track moved");
        }
    }
    state.acoustics = false;
    ui.build(sim, camera, state);
    require(!ui.consumesPointer(camera.width / 2, camera.height / 2), "closed panel swallowed click");
}
} // namespace

int main() {
    try {
        checkPanel();
    } catch (const std::exception &e) {
        std::cerr << "Sound panel test failed: " << e.what() << '\n';
        return 1;
    }
}
