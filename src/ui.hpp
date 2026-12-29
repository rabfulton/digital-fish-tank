#pragma once
#include "renderer.hpp"
#include "storage.hpp"
#include <array>
namespace tank {
enum class UiAction {
    None,
    Beauty,
    Density,
    Regulation,
    Currents,
    Customize,
    CloseCustomize,
    Acoustics,
    CloseAcoustics,
    Graphics,
    CloseGraphics,
    SettingsTabPerformance,
    SettingsTabInterface,
    SetClockMode,
    SetKeepClockHidden,
    SetKeepTitleHidden,
    Cycle,
    CloseCycle,
    ToggleCycle,
    SetCycleInterval,
    CycleIntervalStep,
    ToggleCycleBiome,
    CycleAllBiomes,
    CycleNoBiomes,
    CycleNow,
    ResetCycleOrder,
    CloseHelp,
    ToggleBiomeMenu,
    SelectBiome,
    TogglePaletteMenu,
    SelectPalette,
    OpenPaletteEditor,
    ClosePaletteEditor,
    PaletteEditorPrev,
    PaletteEditorNext,
    PaletteEditorNew,
    PaletteEditorEditName,
    PaletteEditorSelectRole,
    PaletteEditorHue,
    PaletteEditorSat,
    PaletteEditorLight,
    PaletteEditorHarmonize,
    PaletteEditorRandomize,
    PaletteEditorSave,
    PaletteEditorSaveNew,
    PaletteEditorDelete,
    PaletteEditorRevert,
    SetQuality,
    SetSmokeLighting,
    SetMsaa,
    SetRenderScale,
    SetBloomMode,
    SetFpsLimit,
    SetUiScale,
    Pause,
    ToggleClockMode,
    Slower,
    Faster,
    Reset,
    Hide,
    NextPalette,
    PreviousPalette,
    NextBiome,
    PreviousBiome,
    ToggleSound,
    SetSoundVolume,
    ToggleThemeMenu,
    SetSoundTheme,
    ScrollSounds,
    ToggleSoundClass,
    PreviewSoundClass,
    EnableAllSoundClasses,
    UseBiomeMix,
    SelectGroup,
    AddSpecies,
    RemoveGroup,
    SetGroupColor,
    SetGroupCount,
    SetGroupSize,
    SetGroupSchooling,
    SetGroupDepth,
    SetGroupFishModel,
    GroupPagePrev,
    GroupPageNext,
    StudioTabGroups,
    StudioTabTanks,
    LoadTank,
    SaveTank,
    SaveNewTank,
    DeleteTank,
    VoyageShot,
    VoyageCinematic,
    VoyageShotLength,
    VoyageViewToggle,
    WreckSharkCount,
    WreckSharkSize,
    WreckFishCount,
    WreckFishSize,
    WreckFishMix,
    WreckFishBehavior,
    ResetBiomeDefaults,
    TankPagePrev,
    TankPageNext
};
struct UiHit {
    UiAction action = UiAction::None;
    int index{};
    float value{};
};
struct UiState {
    int mode{}, palette{}, biome{}, selected = -1;
    uint32_t selectedGroup = 0;
    int groupPage = 0, tankPage = 0, studioTab = 0, graphicsTab = 0;
    std::string activeTankId = "default";
    bool unsavedChanges = false;
    std::vector<TankConfig> savedTanks;
    bool paused{}, currents{}, help = false, customizer = false, acoustics = false, graphics = false,
        cyclePanel = false, paletteEditor = false;
    CustomPalette paletteDraft{};
    int paletteEditRole = 0;
    bool paletteDraftIsNew = false;
    bool paletteDirty = false;
    bool paletteNameEditing = false;
    float paletteCaretTime = 0.f;
    bool systemClock = false;
    bool keepClockHidden = false;
    bool keepTitleHidden = false;
    BiomeCycleConfig cycle{};
    float cycleRemaining = 300.f;
    int cycleDragSlot = -1;
    int cycleDropSlot = -1;
    bool soundEnabled = true;
    float soundVolume = .65f;
    SoundMixes soundMixes;
    int themeMenu = -1; // highlighted item, or closed
    int biomeMenu = -1;
    bool biomeMenuInStudio = false;
    int paletteMenu = -1;
    bool paletteMenuInStudio = false;
    GraphicsConfig gfx{};
    int recommendedQuality = 2;
    bool hiDpiAtlas = false;
    double gpuMs = 0.;
    float speed = 1, fps{};
    float pointerX = -1.f, pointerY = -1.f;
    bool pointerValid = false;
    float noticeAlpha = 1.f;
    std::string device;
    std::string deviceType;
    std::string notice;
};
class UI {
  public:
    Atlas atlas;
    Mesh mesh;
    void initialize(int drawableW = 1440, int drawableH = 900);
    void build(const Simulation &sim, const Camera &camera, const UiState &state, bool hudVisible = true);
    void buildLoading(int width, int height, float uiScale, int palette, int completed, int total, float elapsed,
                      std::string_view stage);
    UiHit hit(float x, float y) const;
    bool sliderValue(UiAction action, float x, float &value) const;
    bool consumesPointer(float x, float y) const;
    bool wantsHandCursor(float x, float y) const;
    int cycleSlotAt(float x, float y) const;
    int cycleDropSlotAt(float x, float y) const;
    void scrollSounds(float rows);
    void pageSounds(int pages);
    void dragSoundScroll(float y, float grab);
    void scrollPalettes(float rows);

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
        int index{};
    };
    struct Slider {
        float x, y, w, h;
        UiAction action;
        int index{};
    };
    struct Rect {
        float x, y, w, h;
    };
    std::array<Font, 3> fonts;
    std::vector<Button> buttons;
    std::vector<Slider> sliders;
    std::vector<Rect> panels;
    std::vector<Rect> cycleCards;
    float scale = 1;
    float hoverX = -1.f, hoverY = -1.f;
    bool hoverActive = false;
    SoundTheme listTheme = SoundTheme::Acoustic;
    float soundOffset{}, thumbHeight{};
    int soundPage{}, soundLimit{};
    Rect soundTrack{};
    float paletteOffset{};
    int paletteLimit{};
    bool isHovered(float x, float y, float w, float h) const;
    float textWidth(const std::string &s, float size, int font = 0, float spacing = 0) const;
    void text(const std::string &s, float x, float y, float size, Color c, int font = 0, float spacing = 0);
    void button(float x, float y, float w, const char *label, UiAction action, bool active = false, int index = 0,
                float h = 28, float padX = 12, Color accent = Color{.34f, .77f, .65f, .7f},
                float fontSize = 11.5f);
    void slider(float x, float y, float w, float t, UiAction action, Color fill, int index = 0);
    void swatch(float x, float y, float r, Color col, bool active, UiAction action, int index);
};
void preview(const std::string &path, const Mesh &world, const Mesh &ui, const Atlas &atlas,
             const RenderSettings &settings);
} // namespace tank
