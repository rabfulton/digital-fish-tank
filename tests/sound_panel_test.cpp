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
    bool dropdown{};
};

// Sample the actual hit regions, including the clipped ends of both columns.
Visible inspect(UI &ui, const Camera &camera) {
    Visible v;
    for (int y = 0; y < camera.height; y += 7)
        for (int x = 0; x < camera.width; x += 7) {
            auto hit = ui.hit(x, y);
            switch (hit.action) {
            case UiAction::ToggleThemeMenu:
                v.dropdown = true;
                break;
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
    require(v.dropdown && v.previews && v.previews == v.toggles, "missing panel controls");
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
        for (auto info : soundThemes) {
            auto theme = info.id;
            state.soundMixes.theme = theme;
            auto build = [&] {
                ui.build(sim, camera, state);
                return inspect(ui, camera);
            };
            auto top = build();
            require(!top.themes, "closed dropdown exposed theme actions");
            state.themeMenu = int(theme);
            auto menu = build();
            require(menu.themes == (1u << soundThemes.size()) - 1, "menu item obscured");
            state.themeMenu = -1;
            require(build().toggles == top.toggles, "opening dropdown moved the sound list");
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

void checkBottomBarAndCyclePanel() {
    Simulation sim;
    UI ui;
    ui.initialize();
    Camera camera;
    for (int width : {960, 1440}) {
        camera.width = width;
        camera.height = width * 5 / 8;
        UiState state;
        state.gfx.uiScale = width == 960 ? 1.3f : 1.f;
        state.cycle.enabled = true;
        state.cycle.intervalSeconds = 300;
        state.cycle.biomeMask = (1u << 0) | (1u << 4);
        state.cycleRemaining = 125.f;
        ui.build(sim, camera, state);

        // Verify removed view buttons are absent and all 5 left buttons have equal width.
        std::array<UiAction, 5> leftActions = {UiAction::NextBiome, UiAction::NextPalette,
                                               UiAction::Customize, UiAction::Acoustics, UiAction::Cycle};
        std::array<int, 5> minX{99999, 99999, 99999, 99999, 99999};
        std::array<int, 5> maxX{-1, -1, -1, -1, -1};
        int barY = camera.height - int(110.f * std::max(.65f, std::min(camera.width / 1440.f, camera.height / 900.f) *
                                                                   state.gfx.uiScale));
        for (int x = 0; x < camera.width; ++x) {
            auto h = ui.hit(float(x), float(barY));
            require(h.action != UiAction::Beauty && h.action != UiAction::Density &&
                        h.action != UiAction::Regulation,
                    "view mode buttons should be removed from the bottom bar");
            for (size_t i = 0; i < leftActions.size(); ++i)
                if (h.action == leftActions[i]) {
                    minX[i] = std::min(minX[i], x);
                    maxX[i] = std::max(maxX[i], x);
                }
        }
        int baseW = maxX[0] - minX[0] + 1;
        require(baseW > 40, "left bottom bar buttons should be hittable");
        for (size_t i = 1; i < leftActions.size(); ++i) {
            int w = maxX[i] - minX[i] + 1;
            require(std::abs(w - baseW) <= 1, "all left bottom bar buttons should be equal width");
            require(minX[i] > maxX[i - 1], "left bottom bar buttons should not overlap");
        }

        // Open the Cycle modal and verify all controls are exposed and non-obscured.
        state.cyclePanel = true;
        ui.build(sim, camera, state);
        bool hasToggle = false, hasClose = false, hasAll = false, hasNone = false, hasNow = false;
        bool hasStepDown = false, hasStepUp = false;
        int presetHits = 0;
        uint32_t seenPresets = 0, seenBiomes = 0;
        for (int y = 0; y < camera.height; y += 6)
            for (int x = 0; x < camera.width; x += 6) {
                auto h = ui.hit(float(x), float(y));
                switch (h.action) {
                case UiAction::ToggleCycle:
                    hasToggle = true;
                    break;
                case UiAction::CloseCycle:
                    hasClose = true;
                    break;
                case UiAction::CycleAllBiomes:
                    hasAll = true;
                    break;
                case UiAction::CycleNoBiomes:
                    hasNone = true;
                    break;
                case UiAction::CycleNow:
                    hasNow = true;
                    break;
                case UiAction::CycleIntervalStep:
                    if (h.index < 0)
                        hasStepDown = true;
                    else if (h.index > 0)
                        hasStepUp = true;
                    break;
                case UiAction::SetCycleInterval:
                    if (h.index == 30)
                        seenPresets |= 1u << 0;
                    else if (h.index == 60)
                        seenPresets |= 1u << 1;
                    else if (h.index == 300)
                        seenPresets |= 1u << 2;
                    else if (h.index == 900)
                        seenPresets |= 1u << 3;
                    else if (h.index == 1800)
                        seenPresets |= 1u << 4;
                    else if (h.index == 3600)
                        seenPresets |= 1u << 5;
                    presetHits++;
                    break;
                case UiAction::ToggleCycleBiome:
                    if (h.index >= 0 && h.index < int(biomes.size()))
                        seenBiomes |= 1u << h.index;
                    break;
                default:
                    break;
                }
            }
        require(hasToggle && hasClose && hasAll && hasNone && hasNow && hasStepDown && hasStepUp,
                "missing cycle panel controls");
        require(seenPresets == 0x3Fu && presetHits > 0, "missing cycle interval preset buttons");
        require(seenBiomes == allBiomesMask, "not all biomes are toggleable in cycle panel");
    }
}
} // namespace

int main() {
    try {
        checkPanel();
        checkBottomBarAndCyclePanel();
    } catch (const std::exception &e) {
        std::cerr << "UI panel test failed: " << e.what() << '\n';
        return 1;
    }
}
