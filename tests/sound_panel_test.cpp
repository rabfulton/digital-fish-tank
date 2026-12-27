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
        std::array<UiAction, 5> leftActions = {UiAction::ToggleBiomeMenu, UiAction::TogglePaletteMenu,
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

        // Verify Biome and Palette quick-picker popovers expose every option cleanly on screen.
        state.biomeMenu = 0;
        state.biomeMenuInStudio = false;
        ui.build(sim, camera, state);
        uint32_t seenBiomeMenu = 0;
        for (int y = 0; y < camera.height; y += 6)
            for (int x = 0; x < camera.width; x += 6)
                if (auto h = ui.hit(float(x), float(y)); h.action == UiAction::SelectBiome)
                    seenBiomeMenu |= 1u << h.index;
        require(seenBiomeMenu == allBiomesMask, "biome popover should expose all biomes");
        state.biomeMenu = -1;

        state.paletteMenu = 0;
        state.paletteMenuInStudio = false;
        ui.build(sim, camera, state);
        uint32_t seenPaletteMenu = 0;
        bool hasCustomizePalettes = false;
        for (int y = 0; y < camera.height; y += 6)
            for (int x = 0; x < camera.width; x += 6) {
                auto h = ui.hit(float(x), float(y));
                if (h.action == UiAction::SelectPalette)
                    seenPaletteMenu |= 1u << h.index;
                if (h.action == UiAction::OpenPaletteEditor)
                    hasCustomizePalettes = true;
            }
        require(seenPaletteMenu == (1u << paletteCount()) - 1u && hasCustomizePalettes,
                "palette popover should expose all palettes and customize action");
        state.paletteMenu = -1;

        // Verify side-docked Palette Studio exposes all 12 role swatches, 3 HSL sliders, name field, and actions.
        state.paletteEditor = true;
        state.paletteDraft = copyPaletteData(0);
        state.paletteEditRole = 0;
        ui.build(sim, camera, state);
        uint32_t seenRoles = 0;
        bool hasHue = false, hasSat = false, hasLight = false, hasName = false, hasHarm = false, hasRand = false,
             hasSave = false, hasSaveNew = false, hasRevert = false, hasNew = false, hasClosePal = false;
        for (int y = 0; y < camera.height; y += 5)
            for (int x = 0; x < camera.width; x += 5) {
                auto h = ui.hit(float(x), float(y));
                switch (h.action) {
                case UiAction::PaletteEditorSelectRole:
                    seenRoles |= 1u << h.index;
                    break;
                case UiAction::PaletteEditorHue:
                    hasHue = true;
                    break;
                case UiAction::PaletteEditorSat:
                    hasSat = true;
                    break;
                case UiAction::PaletteEditorLight:
                    hasLight = true;
                    break;
                case UiAction::PaletteEditorEditName:
                    hasName = true;
                    break;
                case UiAction::PaletteEditorHarmonize:
                    hasHarm = true;
                    break;
                case UiAction::PaletteEditorRandomize:
                    hasRand = true;
                    break;
                case UiAction::PaletteEditorSave:
                    hasSave = true;
                    break;
                case UiAction::PaletteEditorSaveNew:
                    hasSaveNew = true;
                    break;
                case UiAction::PaletteEditorRevert:
                    hasRevert = true;
                    break;
                case UiAction::PaletteEditorNew:
                    hasNew = true;
                    break;
                case UiAction::ClosePaletteEditor:
                    hasClosePal = true;
                    break;
                default:
                    break;
                }
            }
        require(seenRoles == (1u << paletteRoleCount) - 1u, "palette editor should expose all 12 colour roles");
        require(hasHue && hasSat && hasLight && hasName && hasHarm && hasRand && hasSave && hasSaveNew &&
                    hasRevert && hasNew && hasClosePal,
                "missing palette editor controls");
        state.paletteEditor = false;

        // Open the Cycle modal and verify all controls are exposed, non-obscured, and within viewport.
        state.cyclePanel = true;
        ui.build(sim, camera, state);
        bool hasToggle = false, hasClose = false, hasAll = false, hasNone = false, hasNow = false;
        bool hasStepDown = false, hasStepUp = false, hasResetOrder = false;
        int presetHits = 0;
        uint32_t seenPresets = 0, seenBiomes = 0;
        std::array<int, biomes.size()> biomeMaxY{};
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
                case UiAction::ResetCycleOrder:
                    hasResetOrder = true;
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
                    if (h.index >= 0 && h.index < int(biomes.size())) {
                        seenBiomes |= 1u << h.index;
                        biomeMaxY[size_t(h.index)] = std::max(biomeMaxY[size_t(h.index)], y);
                    }
                    break;
                default:
                    break;
                }
            }
        require(hasToggle && hasClose && hasAll && hasNone && hasNow && hasStepDown && hasStepUp &&
                    hasResetOrder,
                "missing cycle panel controls");
        require(seenPresets == 0x3Fu && presetHits > 0, "missing cycle interval preset buttons");
        require(seenBiomes == allBiomesMask, "not all biomes are toggleable in cycle panel");
        for (size_t i = 0; i < biomes.size(); ++i)
            require(biomeMaxY[i] < barY - 12, "cycle biome card must sit cleanly above the bottom bar");
        // Verify drag-to-reorder slot lookup and live drag preview build cleanly.
        int seenSlots = 0;
        for (int y = 0; y < camera.height; y += 6)
            for (int x = 0; x < camera.width; x += 6)
                if (int slot = ui.cycleSlotAt(float(x), float(y)); slot >= 0)
                    seenSlots |= 1 << slot;
        require(seenSlots == int(allBiomesMask), "all biome slots should be draggable in cycle panel");
        state.cycleDragSlot = 0;
        state.cycleDropSlot = int(biomes.size()) - 1;
        state.pointerX = camera.width * .6f;
        state.pointerY = camera.height * .5f;
        state.pointerValid = true;
        ui.build(sim, camera, state);
        require(ui.cycleDropSlotAt(state.pointerX, state.pointerY) >= 0, "drop slot lookup failed");
        state.cycleDragSlot = -1;
        state.cycleDropSlot = -1;
        state.cyclePanel = false;

        // Help modal exposes CloseHelp and fits on screen.
        state.help = true;
        ui.build(sim, camera, state);
        bool hasCloseHelp = false;
        for (int y = 0; y < camera.height; y += 6)
            for (int x = 0; x < camera.width; x += 6)
                if (ui.hit(float(x), float(y)).action == UiAction::CloseHelp)
                    hasCloseHelp = true;
        require(hasCloseHelp, "help modal should expose CLOSE button");
        state.help = false;
    }
}

void checkSettingsTabsAndHiddenHud() {
    Simulation sim;
    UI ui;
    ui.initialize();
    Camera camera;
    for (int width : {960, 1440}) {
        camera.width = width;
        camera.height = width * 5 / 8;
        UiState state;
        state.gfx.uiScale = width == 960 ? 1.3f : 1.f;
        state.graphics = true;

        // Tab 0: Performance
        state.graphicsTab = 0;
        ui.build(sim, camera, state, true);
        bool hasPerfTab = false, hasIfaceTab = false, hasQuality = false, hasScale = false, hasBloom = false,
             hasFps = false, hasUiScale = false, hasClockMode = false;
        for (int y = 0; y < camera.height; y += 6)
            for (int x = 0; x < camera.width; x += 6) {
                auto h = ui.hit(float(x), float(y));
                if (h.action == UiAction::SettingsTabPerformance)
                    hasPerfTab = true;
                else if (h.action == UiAction::SettingsTabInterface)
                    hasIfaceTab = true;
                else if (h.action == UiAction::SetQuality)
                    hasQuality = true;
                else if (h.action == UiAction::SetRenderScale)
                    hasScale = true;
                else if (h.action == UiAction::SetBloomMode)
                    hasBloom = true;
                else if (h.action == UiAction::SetFpsLimit)
                    hasFps = true;
                else if (h.action == UiAction::SetUiScale)
                    hasUiScale = true;
                else if (h.action == UiAction::SetClockMode)
                    hasClockMode = true;
            }
        require(hasPerfTab && hasIfaceTab && hasQuality && hasScale && hasBloom && hasFps,
                "missing performance settings controls");
        require(!hasUiScale && !hasClockMode, "interface controls leaked onto performance tab");

        // Tab 1: Interface
        state.graphicsTab = 1;
        ui.build(sim, camera, state, true);
        bool hasUiScaleIface = false, hasClockSim = false, hasClockLocal = false;
        bool hasKeepClockOff = false, hasKeepClockOn = false, hasKeepTitleOff = false, hasKeepTitleOn = false;
        bool leakedQuality = false;
        for (int y = 0; y < camera.height; y += 6)
            for (int x = 0; x < camera.width; x += 6) {
                auto h = ui.hit(float(x), float(y));
                if (h.action == UiAction::SetUiScale)
                    hasUiScaleIface = true;
                else if (h.action == UiAction::SetClockMode) {
                    if (h.index == 0)
                        hasClockSim = true;
                    else if (h.index == 1)
                        hasClockLocal = true;
                } else if (h.action == UiAction::SetKeepClockHidden) {
                    if (h.index == 0)
                        hasKeepClockOff = true;
                    else if (h.index == 1)
                        hasKeepClockOn = true;
                } else if (h.action == UiAction::SetKeepTitleHidden) {
                    if (h.index == 0)
                        hasKeepTitleOff = true;
                    else if (h.index == 1)
                        hasKeepTitleOn = true;
                } else if (h.action == UiAction::SetQuality) {
                    leakedQuality = true;
                }
            }
        require(hasUiScaleIface && hasClockSim && hasClockLocal && hasKeepClockOff && hasKeepClockOn &&
                    hasKeepTitleOff && hasKeepTitleOn,
                "missing interface settings controls");
        require(!leakedQuality, "performance controls leaked onto interface tab");

        // Hidden HUD behavior (Tab / screensaver): only requested elements draw, and no UI captures input.
        state.graphics = false;
        state.keepClockHidden = false;
        state.keepTitleHidden = false;
        ui.build(sim, camera, state, false);
        require(ui.mesh.vertices.empty(), "hidden HUD with both options off should draw nothing");

        state.keepClockHidden = true;
        state.keepTitleHidden = false;
        ui.build(sim, camera, state, false);
        size_t clockOnlyVerts = ui.mesh.vertices.size();
        require(clockOnlyVerts > 0, "hidden HUD with clock enabled should draw the clock");
        require(!ui.consumesPointer(camera.width - 60.f, 60.f), "hidden HUD should not consume pointer");

        state.keepClockHidden = true;
        state.keepTitleHidden = true;
        ui.build(sim, camera, state, false);
        require(ui.mesh.vertices.size() > clockOnlyVerts,
                "hidden HUD with clock and title enabled should draw both");
    }
}
void checkShoalPanel() {
    Simulation sim;
    UI ui;
    ui.initialize();
    UiState state;
    state.customizer = true;
    Camera camera;
    for (int width : {960, 1440}) {
        camera.width = width;
        camera.height = width * 5 / 8;
        state.gfx.uiScale = width == 960 ? 1.3f : 1.f;
        for (int group : {0, 2, 3, 4}) {
            state.selectedGroup = sim.groups[group].id;
            ui.build(sim, camera, state);
            unsigned models = 0, profiles = 0, depths = 0;
            bool count = false, size = false;
            for (int y = 0; y < camera.height; y += 6)
                for (int x = 0; x < camera.width; x += 6) {
                    auto hit = ui.hit(x, y);
                    if (hit.action == UiAction::SetGroupFishModel)
                        models |= 1u << hit.index;
                    if (hit.action == UiAction::SetGroupSchooling)
                        profiles |= 1u << hit.index;
                    if (hit.action == UiAction::SetGroupDepth)
                        depths |= 1u << hit.index;
                    count |= hit.action == UiAction::SetGroupCount;
                    size |= hit.action == UiAction::SetGroupSize;
                }
            require(count && size, "group sliders must remain accessible");
            require(depths == 31, "all five distances are accessible for every Luminous Deep resident");
            require(group == 0 ? models == 7 && profiles == 15 : !models && !profiles,
                    "only a shoal has fish models and schooling profiles");
        }
    }
    state.biome = 6;
    sim.setBiome(state.biome);
    sim.loadGroups(Simulation::defaultBiomeGroups(6));
    for (size_t g = 0; g < sim.groups.size(); ++g) {
        state.selectedGroup = sim.groups[g].id;
        ui.build(sim, camera, state);
        unsigned depths = 0;
        for (int y = 0; y < camera.height; y += 6)
            for (int x = 0; x < camera.width; x += 6)
                if (auto hit = ui.hit(x, y); hit.action == UiAction::SetGroupDepth)
                    depths |= 1u << hit.index;
        bool expectDepth = sim.groups[g].species != Species::Eel;
        require(depths == (expectDepth ? 31u : 0u),
                "Whale Fall exposes all five depth preferences for shoal, shrimp and squid only");
    }
    state.biome = 2;
    sim.setBiome(state.biome);
    sim.loadGroups(Simulation::defaultBiomeGroups(2));
    for (size_t g = 0; g < sim.groups.size(); ++g) {
        state.selectedGroup = sim.groups[g].id;
        ui.build(sim, camera, state);
        unsigned depths = 0;
        for (int y = 0; y < camera.height; y += 6)
            for (int x = 0; x < camera.width; x += 6)
                if (auto hit = ui.hit(x, y); hit.action == UiAction::SetGroupDepth)
                    depths |= 1u << hit.index;
        bool expectDepth = deepFish(sim.groups[g].species) || sim.groups[g].species == Species::Shrimp ||
                           sim.groups[g].species == Species::Squid;
        require(depths == (expectDepth ? 31u : 0u),
                "Sulphur Spires exposes all five depth preferences for shoals, hunters, shrimp, and squid");
    }
    state.biome = 4;
    sim.setBiome(state.biome);
    sim.loadGroups(Simulation::defaultBiomeGroups(4));
    state.selectedGroup = sim.groups.front().id;
    ui.build(sim, camera, state);
    for (int y = 0; y < camera.height; y += 6)
        for (int x = 0; x < camera.width; x += 6)
            require(ui.hit(x, y).action != UiAction::SetGroupDepth, "Sunlit Reef keeps its existing controls");
}
void checkVoyageBar() {
    Simulation sim;
    sim.setBiome(openVoyage);
    UI ui;
    ui.initialize();
    UiState state;
    state.biome = openVoyage;
    Camera camera;
    for (int width : {960, 1440}) {
        camera.width = width;
        camera.height = width * 5 / 8;
        state.gfx.uiScale = width == 960 ? 1.3f : 1.f;
        ui.build(sim, camera, state);
        bool cinematic = false;
        unsigned shots = 0;
        float first = 1, last = 0;
        for (int y = camera.height - 130; y < camera.height; y += 4) {
            for (int x = 0; x < width; ++x) {
                auto hit = ui.hit(x, y);
                if (hit.action == UiAction::VoyageCinematic)
                    cinematic = true;
                if (hit.action == UiAction::VoyageShot)
                    shots |= 1u << hit.index;
                if (hit.action == UiAction::VoyageShotLength) {
                    first = std::min(first, hit.value);
                    last = std::max(last, hit.value);
                }
            }
        }
        require(cinematic && shots == (1u << int(voyage::Shot::Count)) - 1, "missing camera controls");
        require(first < .02f && last > .98f, "shot length slider obscured");
        state.customizer = true;
        ui.build(sim, camera, state);
        unsigned views = 0;
        for (int y = 0; y < camera.height; y += 6)
            for (int x = 0; x < camera.width; x += 6) {
                auto hit = ui.hit(x, y);
                if (hit.action == UiAction::VoyageViewToggle)
                    views |= 1u << hit.index;
            }
        require(views == voyage::allViews, "missing cinematic view toggles");
        state.customizer = false;
    }

    // The wreck readout follows the live population, independent of Open Voyage.
    sim.setBiome(shipwreckBiome);
    state.biome = shipwreckBiome;
    ui.build(sim, camera, state);
    auto wreckHud = ui.mesh.vertices.size();
    sim.journey.swimmer.speed = 0.f;
    ui.build(sim, camera, state);
    require(ui.mesh.vertices.size() == wreckHud, "shipwreck HUD shows turtle speed");
    auto population = sim.wreck.population;
    population.fishCount = 0;
    sim.wreck.applyPopulation(population);
    ui.build(sim, camera, state);
    require(ui.mesh.vertices.size() < wreckHud, "shipwreck HUD did not update the reef fish count");
    sim.wreck.applyPopulation({});

    // Shipwreck Ecosystem Studio exposes shark, reef-fish and cinematic-view controls cleanly at every scale.
    state.customizer = true;
    for (int width : {960, 1440}) {
        camera.width = width;
        camera.height = width * 5 / 8;
        state.gfx.uiScale = width == 960 ? 1.3f : 1.f;
        ui.build(sim, camera, state);
        bool sharkCount = false, sharkSize = false, fishCount = false, fishSize = false;
        unsigned mixes = 0, behaviors = 0, views = 0;
        for (int y = 0; y < camera.height; y += 6)
            for (int x = 0; x < camera.width; x += 6) {
                auto hit = ui.hit(x, y);
                sharkCount |= hit.action == UiAction::WreckSharkCount;
                sharkSize |= hit.action == UiAction::WreckSharkSize;
                fishCount |= hit.action == UiAction::WreckFishCount;
                fishSize |= hit.action == UiAction::WreckFishSize;
                if (hit.action == UiAction::WreckFishMix)
                    mixes |= 1u << hit.index;
                if (hit.action == UiAction::WreckFishBehavior)
                    behaviors |= 1u << hit.index;
                if (hit.action == UiAction::VoyageViewToggle)
                    views |= 1u << hit.index;
            }
        require(sharkCount && sharkSize && fishCount && fishSize, "missing Shipwreck shark/fish sliders");
        require(mixes == 15u && behaviors == 7u, "missing Shipwreck fish species mix or behaviour pills");
        require(views == voyage::allViews, "missing Shipwreck cinematic view toggles");
    }
}
} // namespace

int main() {
    try {
        checkPanel();
        checkBottomBarAndCyclePanel();
        checkSettingsTabsAndHiddenHud();
        checkShoalPanel();
        checkVoyageBar();
    } catch (const std::exception &e) {
        std::cerr << "UI panel test failed: " << e.what() << '\n';
        return 1;
    }
}
