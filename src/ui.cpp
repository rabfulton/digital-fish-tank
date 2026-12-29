#include "ui.hpp"
#include <SDL.h>
#include <SDL_ttf.h>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <stdexcept>
namespace tank {
static std::string groupName(const CreatureGroup &group) {
    if (group.species == Species::Shoal) {
        if (group.fishModel == FishModel::Reef)
            return "REEF SHOAL";
        if (group.fishModel == FishModel::Sardine)
            return "SARDINE SHOAL";
    }
    return std::string(speciesSpec(group.species).name);
}
static std::string fontPath(const char *env, const char *bundled, std::initializer_list<const char *> paths) {
    if (auto p = std::getenv(env); p && std::filesystem::exists(p))
        return p;
    if (auto dir = resourceDirectory(); !dir.empty()) {
        auto font = dir / "fonts" / bundled;
        if (std::filesystem::is_regular_file(font)) {
            // SDL_ttf takes UTF-8 paths even on Windows.
            auto utf8 = font.u8string();
            return {utf8.begin(), utf8.end()};
        }
    }
    for (auto p : paths)
        if (std::filesystem::exists(p))
            return p;
    throw std::runtime_error(std::string("No usable font found. Set ") + env + " to a TrueType font path.");
}
void UI::initialize(int drawableW, int drawableH) {
    if (TTF_Init() != 0)
        throw std::runtime_error(TTF_GetError());
    std::string sans = fontPath(
        "TANK_FONT", "DejaVuSans.ttf",
        {"/usr/share/fonts/TTF/DejaVuSans.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
         "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf", "/usr/share/fonts/dejavu/DejaVuSans.ttf",
         "/usr/share/fonts/liberation-sans/LiberationSans-Regular.ttf",
         "/usr/share/fonts/truetype/liberation2/LiberationSans-Regular.ttf"});
    std::string serif = fontPath(
        "TANK_SERIF_FONT", "DejaVuSerif.ttf",
        {"/usr/share/fonts/TTF/NotoSerifNerdFont-Light.ttf", "/usr/share/fonts/TTF/DejaVuSerif.ttf",
         "/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf",
         "/usr/share/fonts/dejavu-serif-fonts/DejaVuSerif.ttf", "/usr/share/fonts/dejavu/DejaVuSerif.ttf",
         "/usr/share/fonts/truetype/liberation2/LiberationSerif-Regular.ttf"});
    std::string mono = fontPath("TANK_MONO_FONT", "DejaVuSansMono.ttf",
                                {"/usr/share/fonts/TTF/DejaVuSansMono.ttf",
                                 "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
                                 "/usr/share/fonts/dejavu-sans-mono-fonts/DejaVuSansMono.ttf",
                                 "/usr/share/fonts/dejavu/DejaVuSansMono.ttf",
                                 "/usr/share/fonts/truetype/liberation2/LiberationMono-Regular.ttf"});
    float baseScale = std::max(.65f, std::min(drawableW / 1440.f, drawableH / 900.f));
    int mult = baseScale > 1.35f ? 2 : 1;
    atlas.width = 2048 * mult;
    atlas.height = 1024 * mult;
    atlas.pixels.assign(size_t(atlas.width) * atlas.height, 0);
    int cursorX = 2 * mult, cursorY = 2 * mult, rowHeight = 0;
    for (int i = 0; i < 3; i++) {
        std::string path = i == 0 ? sans : i == 1 ? serif : mono;
        TTF_Font *font = TTF_OpenFont(path.c_str(), (i == 0 ? 36 : i == 1 ? 76 : 28) * mult);
        if (!font)
            throw std::runtime_error(TTF_GetError());
        fonts[i].height = float(TTF_FontHeight(font));
        for (int c = 32; c < 127; c++) {
            SDL_Surface *source = TTF_RenderGlyph_Blended(font, Uint16(c), SDL_Color{255, 255, 255, 255});
            if (!source) {
                TTF_CloseFont(font);
                throw std::runtime_error(TTF_GetError());
            }
            SDL_Surface *rgba = SDL_ConvertSurfaceFormat(source, SDL_PIXELFORMAT_RGBA32, 0);
            SDL_FreeSurface(source);
            if (!rgba) {
                TTF_CloseFont(font);
                throw std::runtime_error(SDL_GetError());
            }
            if (cursorX + rgba->w + 2 > atlas.width) {
                cursorX = 2;
                cursorY += rowHeight + 2;
                rowHeight = 0;
            }
            if (cursorY + rgba->h + 2 > atlas.height) {
                SDL_FreeSurface(rgba);
                TTF_CloseFont(font);
                throw std::runtime_error("Font atlas overflow");
            }
            int advance;
            TTF_GlyphMetrics(font, Uint16(c), nullptr, nullptr, nullptr, nullptr, &advance);
            fonts[i].glyphs[c - 32] = {float(cursorX), float(cursorY), float(rgba->w), float(rgba->h),
                                       float(advance)};
            auto *pixels = static_cast<unsigned char *>(rgba->pixels);
            for (int y = 0; y < rgba->h; y++)
                for (int x = 0; x < rgba->w; x++)
                    atlas.pixels[size_t(cursorY + y) * atlas.width + cursorX + x] =
                        pixels[y * rgba->pitch + x * 4 + 3];
            cursorX += rgba->w + 2;
            rowHeight = std::max(rowHeight, rgba->h);
            SDL_FreeSurface(rgba);
        }
        TTF_CloseFont(font);
        cursorX = 2;
        cursorY += rowHeight + 2;
        rowHeight = 0;
    }
    TTF_Quit();
}
float UI::textWidth(const std::string &s, float size, int font, float spacing) const {
    if (fonts[font].height <= 0.f)
        return 0.f;
    float factor = size / fonts[font].height;
    float width = 0.f;
    bool any = false;
    for (unsigned char ch : s) {
        if (ch < 32 || ch > 126)
            continue;
        if (any)
            width += spacing;
        width += fonts[font].glyphs[ch - 32].advance * factor;
        any = true;
    }
    return width;
}
void UI::text(const std::string &s, float x, float y, float size, Color c, int font, float spacing) {
    float factor = size / fonts[font].height * scale;
    x *= scale;
    y *= scale;
    for (unsigned char ch : s) {
        if (ch < 32 || ch > 126)
            continue;
        auto g = fonts[font].glyphs[ch - 32];
        float w = g.w * factor, h = g.h * factor;
        float u = g.x / atlas.width, v = g.y / atlas.height, du = g.w / atlas.width, dv = g.h / atlas.height;
        Vertex a{x, y, u, v, c.r, c.g, c.b, c.a}, b{x + w, y, u + du, v, c.r, c.g, c.b, c.a},
            d{x, y + h, u, v + dv, c.r, c.g, c.b, c.a}, e{x + w, y + h, u + du, v + dv, c.r, c.g, c.b, c.a};
        mesh.vertices.insert(mesh.vertices.end(), {a, b, d, d, b, e});
        x += g.advance * factor + spacing * scale;
    }
}
bool UI::isHovered(float x, float y, float w, float h) const {
    return hoverActive && hoverX >= x * scale && hoverX < (x + w) * scale && hoverY >= y * scale &&
           hoverY < (y + h) * scale;
}
void UI::button(float x, float y, float w, const char *label, UiAction action, bool active, int index, float h,
                float padX, Color accent, float fontSize) {
    bool hovered = isHovered(x, y, w, h);
    Color col = active   ? Color{.86f, .98f, .92f, 1}
                : hovered ? Color{.76f, .92f, .89f, 1}
                          : Color{.5f, .68f, .71f, .94f};
    if (active) {
        mesh.rect(x * scale, y * scale, w * scale, h * scale,
                  hovered ? Color{.18f, .38f, .40f, .56f} : Color{.14f, .31f, .33f, .44f});
        mesh.rect(x * scale, (y + h - 1) * scale, w * scale, scale, accent);
    } else {
        mesh.rect(x * scale, y * scale, w * scale, h * scale,
                  hovered ? Color{.11f, .23f, .28f, .46f} : Color{.06f, .13f, .17f, .28f});
        if (hovered)
            mesh.rect(x * scale, (y + h - 1) * scale, w * scale, scale, accent.alpha(.42f));
    }
    text(label, x + padX, y + (h - fontSize * 1.15f) * .5f, fontSize, col, 0, .35f);
    buttons.push_back({x * scale, y * scale, w * scale, h * scale, action, index});
}
void UI::slider(float x, float y, float w, float t, UiAction action, Color fill, int index) {
    t = clamp(t);
    bool hovered = isHovered(x, y - 3, w, 30);
    float trackY = y + 10;
    mesh.rect(x * scale, trackY * scale, w * scale, 5 * scale,
              hovered ? Color{.16f, .32f, .38f, .86f} : Color{.12f, .25f, .3f, .75f});
    mesh.rect(x * scale, trackY * scale, w * t * scale, 5 * scale, fill.alpha(hovered ? .95f : .86f));
    float knobX = x + w * t;
    if (hovered)
        mesh.disc({knobX * scale, (trackY + 2.5f) * scale}, 11.5f * scale, 11.5f * scale,
                  fill.alpha(.28f), fill.alpha(0.f), 0, 16);
    float knobR = hovered ? 9.f : 8.f;
    mesh.disc({knobX * scale, (trackY + 2.5f) * scale}, knobR * scale, knobR * scale,
              Color{.90f, .98f, .95f, .99f}, fill.alpha(.48f), 0, 16);
    sliders.push_back({x * scale, (y - 3) * scale, w * scale, 30 * scale, action, index});
}
void UI::swatch(float x, float y, float r, Color col, bool active, UiAction action, int index) {
    bool hovered = isHovered(x - r - 4, y - r - 4, (r + 4) * 2, (r + 4) * 2);
    if (active || hovered) {
        mesh.disc({x * scale, y * scale}, (r + 3.5f) * scale, (r + 3.5f) * scale,
                  Color{.85f, .96f, .92f, active ? .95f : .52f}, Color{.85f, .96f, .92f, .12f}, 0, 18);
        mesh.disc({x * scale, y * scale}, (r + 1.4f) * scale, (r + 1.4f) * scale,
                  Color{.01f, .025f, .035f, 1}, Color{.01f, .025f, .035f, 1}, 0, 18);
    }
    mesh.disc({x * scale, y * scale}, r * scale, r * scale, col.alpha(.95f), col.alpha(.75f), 0, 16);
    buttons.push_back({(x - r - 4) * scale, (y - r - 4) * scale, (r + 4) * 2 * scale, (r + 4) * 2 * scale,
                       action, index});
}
void UI::scrollSounds(float rows) {
    // Keep fractional trackpad motion, but draw and hit-test whole rows.
    soundOffset = clamp(soundOffset + rows, 0.f, float(soundLimit));
}
void UI::pageSounds(int pages) {
    scrollSounds(float(pages * soundPage));
}
void UI::dragSoundScroll(float y, float grab) {
    if (soundTrack.h > thumbHeight)
        soundOffset = soundLimit * clamp((y - soundTrack.y - grab) / (soundTrack.h - thumbHeight));
}
void UI::scrollPalettes(float rows) {
    paletteOffset = clamp(paletteOffset + rows, 0.f, float(paletteLimit));
}
UiHit UI::hit(float x, float y) const {
    if (x >= soundTrack.x && x < soundTrack.x + soundTrack.w && y >= soundTrack.y &&
        y < soundTrack.y + soundTrack.h) {
        float grab = y - soundTrack.y - soundOffset * (soundTrack.h - thumbHeight) / soundLimit;
        return {UiAction::ScrollSounds, 0, grab >= 0 && grab <= thumbHeight ? grab : thumbHeight * .5f};
    }
    for (auto s : sliders)
        if (x >= s.x && x < s.x + s.w && y >= s.y && y < s.y + s.h)
            return {s.action, s.index, clamp((x - s.x) / std::max(1.f, s.w))};
    // Reverse order so top-most modal buttons win over underlying controls.
    for (int i = int(buttons.size()) - 1; i >= 0; i--) {
        auto b = buttons[size_t(i)];
        if (x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h)
            return {b.action, b.index, 0};
    }
    return {};
}
bool UI::sliderValue(UiAction action, float x, float &value) const {
    for (auto s : sliders)
        if (s.action == action) {
            value = clamp((x - s.x) / std::max(1.f, s.w));
            return true;
        }
    return false;
}
bool UI::consumesPointer(float x, float y) const {
    if (hit(x, y).action != UiAction::None)
        return true;
    for (auto p : panels)
        if (x >= p.x && x < p.x + p.w && y >= p.y && y < p.y + p.h)
            return true;
    return false;
}
bool UI::wantsHandCursor(float x, float y) const {
    return hit(x, y).action != UiAction::None;
}
int UI::cycleSlotAt(float x, float y) const {
    for (size_t i = 0; i < cycleCards.size(); ++i) {
        const auto &r = cycleCards[i];
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h)
            return int(i);
    }
    return -1;
}
int UI::cycleDropSlotAt(float x, float y) const {
    if (cycleCards.empty())
        return -1;
    int best = 0;
    float bestDist = 1e30f;
    for (size_t i = 0; i < cycleCards.size(); ++i) {
        const auto &r = cycleCards[i];
        float cx = r.x + r.w * .5f;
        float cy = r.y + r.h * .5f;
        float dx = (x - cx) * .85f;
        float dy = y - cy;
        float d2 = dx * dx + dy * dy;
        if (d2 < bestDist) {
            bestDist = d2;
            best = int(i);
        }
    }
    return best;
}
void UI::build(const Simulation &sim, const Camera &camera, const UiState &state, bool hudVisible) {
    mesh.vertices.clear();
    buttons.clear();
    sliders.clear();
    panels.clear();
    cycleCards.clear();
    soundTrack = {};
    hoverX = state.pointerX;
    hoverY = state.pointerY;
    hoverActive = hudVisible && state.pointerValid && state.cycleDragSlot < 0;
    bool showTitle = hudVisible || state.keepTitleHidden;
    bool showClock = hudVisible || state.keepClockHidden;
    if (!hudVisible && !showTitle && !showClock)
        return;
    scale = std::max(.65f, std::min(camera.width / 1440.f, camera.height / 900.f) *
                               clamp(state.gfx.uiScale, .85f, 1.30f));
    float w = camera.width / scale, h = camera.height / scale;
    Color bright{.82f, .91f, .88f, 1}, muted{.45f, .64f, .66f, 1}, faint{.34f, .5f, .54f, 1},
        mint = paletteAt(state.palette).accent;
    // Soft edge shading keeps the habitat visible through the instrument overlay.
    if (showTitle || showClock) {
        for (int i = 0; i < 70; i++)
            mesh.rect(0, i * 2 * scale, camera.width, 2 * scale,
                      Color{.008f, .021f, .03f, .38f * (1 - i / 70.f)});
    }
    if (state.biome == 5 || state.biome == 7 || state.biome == silverTide) {
        // The backlit surface can pass directly under the readouts.
        Color shade{.002f, .012f, .015f, .84f};
        if (showTitle)
            mesh.disc({62 * scale, 96 * scale}, 430 * scale, 330 * scale, shade, shade.alpha(0));
        if (showClock)
            mesh.disc({(w - 100) * scale, 14 * scale}, 255 * scale, 190 * scale, shade, shade.alpha(0));
    }
    // The moving Voyage camera can frame featureless blue water. Keep
    // contrast local to the lettering so the background stays continuous.
    auto readout = [&](const std::string &label, float x, float y, float size, Color color,
                       int font = 0, float spacing = 0.f) {
        if (isDirected3dBiome(state.biome))
            text(label, x, y + 1.f, size, {.002f, .012f, .025f, .78f}, font, spacing);
        text(label, x, y, size, color, font, spacing);
    };
    Color secondary = isDirected3dBiome(state.biome) ? Color{.70f, .84f, .86f, 1} : muted;
    if (showTitle) {
        const auto &headerBiome = biomes[size_t(std::clamp(state.biome, 0, int(biomes.size()) - 1))];
        readout("DIGITAL FISH TANK", 36, 27, 11, mint, 0, 2.7f);
        readout(std::string(headerBiome.name), 34, 48, 43, bright, 1);
        readout(std::string(headerBiome.subtitle), 37, 101, 13, secondary);
    }
    float rightEdge = w - 36.f;
    if (hudVisible) {
        std::string statusLabel = state.paused ? "BIOSPHERE PAUSED" : "BIOSPHERE LIVE";
        float statusX = rightEdge - textWidth(statusLabel, 11, 0, 1.4f);
        mesh.disc({(statusX - 12.f) * scale, 34.f * scale}, 2.5f * scale, 2.5f * scale, mint, mint.alpha(.2f),
                  0, 12);
        readout(statusLabel, statusX, 27, 11, state.paused ? Color{1, .67f, .35f, 1} : mint, 0, 1.4f);
    }
    if (showClock) {
        std::ostringstream clock;
        if (state.systemClock) {
            std::time_t now = std::time(nullptr);
            std::tm local{};
#ifdef _WIN32
            localtime_s(&local, &now);
#else
            localtime_r(&now, &local);
#endif
            clock << std::setfill('0') << std::setw(2) << local.tm_hour << ":" << std::setw(2)
                  << local.tm_min << ":" << std::setw(2) << local.tm_sec;
        } else {
            int seconds = std::max(0, int(sim.time));
            clock << std::setfill('0') << std::setw(2) << seconds / 3600 << ":" << std::setw(2)
                  << seconds / 60 % 60 << ":" << std::setw(2) << seconds % 60;
        }
        std::string clockStr = clock.str();
        float clockX = rightEdge - textWidth(clockStr, 25, 2);
        readout(clockStr, clockX, 49, 25, bright, 2);
        std::string clockCaption = state.systemClock ? "LOCAL / SYSTEM TIME" : "ELAPSED / SIMULATION";
        float captionX = rightEdge - textWidth(clockCaption, 9, 0, 1.1f);
        readout(clockCaption, captionX, 80, 9, isDirected3dBiome(state.biome) ? secondary : faint, 0, 1.1f);
        if (hudVisible) {
            float clockHitLeft = std::min(clockX, captionX) - 8.f;
            float clockHitRight = rightEdge + 8.f;
            if (isHovered(clockHitLeft, 45.f, clockHitRight - clockHitLeft, 51.f))
                mesh.rect(clockHitLeft * scale, 45.f * scale, (clockHitRight - clockHitLeft) * scale,
                          51.f * scale, Color{.12f, .24f, .28f, .24f});
            buttons.push_back({clockHitLeft * scale, 45.f * scale, (clockHitRight - clockHitLeft) * scale,
                               51.f * scale, UiAction::ToggleClockMode, 0});
        }
    }
    if (!hudVisible)
        return;
    bool bottomPopoverOpen = (state.biomeMenu >= 0 && !state.biomeMenuInStudio) ||
                             (state.paletteMenu >= 0 && !state.paletteMenuInStudio);
    float by = h - 122;
    mesh.rect(30 * scale, (by - 7) * scale, (w - 60) * scale, 98 * scale, Color{.008f, .02f, .029f, .64f});
    mesh.line({30 * scale, (by - 7) * scale}, {(w - 30) * scale, (by - 7) * scale}, scale,
              Color{.25f, .48f, .49f, .26f});
    panels.push_back({30 * scale, (by - 7) * scale, (w - 60) * scale, 98 * scale});
    auto formatCountdown = [](int secs) {
        int s = std::max(0, secs);
        std::ostringstream cs;
        cs << std::setfill('0') << std::setw(2) << (s / 60) << ":" << std::setw(2) << (s % 60);
        return cs.str();
    };
    auto formatSpeed = [](float sp) {
        std::ostringstream ss;
        if (std::abs(sp - .25f) < .01f)
            ss << "0.25x";
        else
            ss << std::fixed << std::setprecision(1) << sp << "x";
        return ss.str();
    };
    std::string activePalName = std::string(paletteAt(state.palette).name);
    if (activePalName.size() > 16)
        activePalName = activePalName.substr(0, 15) + "..";
    std::string paletteLabel = "P  " + activePalName;
    int nextCycleBiome = state.cycle.nextBiome(state.biome);
    bool cycleActive = state.cycle.enabled && nextCycleBiome >= 0 && nextCycleBiome != state.biome;
    std::string cycleLabel =
        cycleActive         ? "T  CYCLE  " + formatCountdown(int(std::ceil(state.cycleRemaining)))
        : state.cycle.enabled ? "T  CYCLE  ON"
                              : "T  CYCLE";
    float minLeftBtnW = 156.f;
    for (int i = 0; i < builtinPaletteCount; ++i)
        minLeftBtnW = std::max(minLeftBtnW, textWidth("P  " + std::string(palettes[size_t(i)].name), 11.5f, 0, .35f) + 46.f);
    minLeftBtnW = std::max(minLeftBtnW, textWidth(paletteLabel, 11.5f, 0, .35f) + 46.f);
    minLeftBtnW = std::max(minLeftBtnW, textWidth("T  CYCLE  00:00", 11.5f, 0, .35f) + 24.f);
    constexpr float leftBtnGap = 8.f;
    float maxLeftBtnW = (w - 340.f - 38.f - 16.f - leftBtnGap * 4.f) * .2f;
    float leftBtnW = std::min(minLeftBtnW, std::max(96.f, maxLeftBtnW));
    auto drawChevron = [&](float cx, float cy, bool up, Color col) {
        float dy = up ? -2.4f : 2.4f;
        for (float dx : {-4.f, 4.f})
            mesh.line({(cx + dx) * scale, (cy - dy) * scale}, {cx * scale, (cy + dy) * scale}, 1.5f * scale,
                      col);
    };
    auto leftButton = [&](int idx, const char *label, UiAction action, bool active, int actionIndex = 0,
                          bool withChevron = false, bool chevronDown = false, bool withLeftDot = false) {
        float bx = 38.f + float(idx) * (leftBtnW + leftBtnGap);
        float leftInset = withLeftDot ? 18.f : 0.f;
        float rightInset = withChevron ? 16.f : 0.f;
        float availW = std::max(24.f, leftBtnW - leftInset - rightInset);
        float padX = leftInset + std::max(4.f, (availW - textWidth(label, 11.5f, 0, .35f)) * .5f);
        button(bx, by, leftBtnW, label, action, active, actionIndex, 28, padX, mint.alpha(.85f));
        if (withChevron)
            drawChevron(bx + leftBtnW - 12.f, by + 14.f, !chevronDown,
                        active ? mint : Color{.5f, .68f, .71f, .85f});
        return bx;
    };
    bool biomePopOpen = state.biomeMenu >= 0 && !state.biomeMenuInStudio;
    bool palettePopOpen = state.paletteMenu >= 0 && !state.paletteMenuInStudio;
    float biomeBtnX = leftButton(0, "B  BIOME", UiAction::ToggleBiomeMenu, biomePopOpen, 0, true, biomePopOpen);
    float palBtnX = leftButton(1, paletteLabel.c_str(), UiAction::TogglePaletteMenu,
                               palettePopOpen || state.paletteEditor, 0, true, palettePopOpen, true);
    mesh.disc({(palBtnX + 11.f) * scale, (by + 14.f) * scale}, 3.0f * scale, 3.0f * scale, mint,
              mint.alpha(.25f), 0, 12);
    leftButton(2, "K  ECOSYSTEM", UiAction::Customize, state.customizer);
    float acBtnX = leftButton(3, state.soundEnabled ? "A  ACOUSTICS" : "A  MUTED", UiAction::Acoustics,
                              state.acoustics, 0, false, false, !state.soundEnabled);
    if (!state.soundEnabled) {
        Color warn{1.f, .62f, .32f, .95f};
        mesh.disc({(acBtnX + 12.f) * scale, (by + 14.f) * scale}, 3.0f * scale, 3.0f * scale, warn,
                  warn.alpha(.25f), 0, 12);
    }
    leftButton(4, cycleLabel.c_str(), UiAction::Cycle, state.cyclePanel || state.cycle.enabled);
    button(w - 340, by, 92, state.paused ? "RESUME" : "PAUSE", UiAction::Pause, state.paused);
    button(w - 242, by, 30, "-", UiAction::Slower, false, 0, 28, 10);
    std::string speedStr = formatSpeed(state.speed);
    float speedX = (w - 212.f) + (59.f - textWidth(speedStr, 13, 2)) * .5f;
    text(speedStr, speedX, by + 6, 13, bright, 2);
    button(w - 153, by, 30, "+", UiAction::Faster, false, 0, 28, 9);
    button(w - 113, by, 73, "RESEED", UiAction::Reset);
    std::vector<int> shownSpecies;
    for (int i = 0; i < speciesCount; i++)
        if (sim.stats.counts[size_t(i)] > 0)
            shownSpecies.push_back(i);
    bool travelling = isDirected3dBiome(state.biome);
    bool wreckMode = state.biome == shipwreckBiome;
    const auto &directorTuning = wreckMode ? sim.wreck.director.tuning : sim.journey.director.tuning;
    voyage::Shot activeShot = wreckMode ? sim.wreck.director.current() : sim.journey.director.current();
    if (travelling) {
        float paceWidth = clamp(.18f * w, 142.f, 290.f);
        float width = (w - 124.f - paceWidth) / 7.f;
        float font = clamp(width / 7.8f, 8.f, 11.f);
        auto cameraButton = [&](float x, const char *label, UiAction action, bool active, int index = 0) {
            float pad = std::max(2.f, (width - 6 - textWidth(label, font, 0, .35f)) * .5f);
            button(x, by + 45, width - 6, label, action, active, index, 29, pad, mint, font);
        };
        cameraButton(42, "CINEMATIC", UiAction::VoyageCinematic, directorTuning.autoDirect);
        float x = 42 + width + 10, track = paceWidth - 26;
        auto seconds = std::to_string(directorTuning.shotSeconds) + " s";
        Color accent = directorTuning.autoDirect ? mint : muted;
        text("AVG SHOT", x, by + 41, 10, accent, 0, 1.f);
        text(seconds, x + track - textWidth(seconds, 12, 2), by + 39, 12, bright, 2);
        float t = float(directorTuning.shotSeconds - voyage::minShotSeconds) /
                  (voyage::maxShotSeconds - voyage::minShotSeconds);
        slider(x, by + 54, track, t, UiAction::VoyageShotLength, accent);
        constexpr const char *voyageLabels[] = {"CHASE", "TOP DOWN", "SIDE", "LOW ANGLE", "ORBIT", "FLY-BY"};
        constexpr const char *wreckLabels[] = {"WRECK", "OVERHEAD", "SHARK", "LOOKOUT", "BOW", "FLY-BY"};
        const char *const *labels = wreckMode ? wreckLabels : voyageLabels;
        for (int i = 0; i < int(voyage::Shot::Count); ++i)
            cameraButton(42 + paceWidth + (i + 1) * width, labels[i], UiAction::VoyageShot,
                         int(activeShot) == i, i);
    } else if (shownSpecies.empty())
        for (int i = 0; i < speciesCount; i++)
            if (Species(i) != Species::Sardine)
                shownSpecies.push_back(i);
    float itemW = std::min(198.f, (w - 140.f) / float(std::max<size_t>(1, shownSpecies.size())));
    for (size_t idx = 0; idx < shownSpecies.size(); idx++) {
        int i = shownSpecies[idx];
        float x = 46 + float(idx) * itemW;
        Color col = paletteSwatch(state.palette, speciesSpec(Species(i)).defaultColorSlot);
        mesh.disc({x * scale, (by + 53) * scale}, 2.5f * scale, 2.5f * scale, col, col.alpha(.1f), 0, 12);
        text(Species(i) == Species::Shoal ? "SHOAL" : std::string(speciesCatalog[size_t(i)].name),
             x + 12, by + 41, 10, muted, 0, .65f);
        text(std::to_string(sim.stats.counts[size_t(i)]), x + 12, by + 56, 19, bright, 2);
    }
    // Discrete gear icon button in the bottom-right corner of the interface bar for Graphics settings.
    {
        float gs = 28.f;
        float gx = w - 68.f, gy = by + 50.f;
        bool gHover = isHovered(gx, gy, gs, gs);
        mesh.rect(gx * scale, gy * scale, gs * scale, gs * scale,
                  state.graphics ? Color{.09f, .22f, .27f, .72f}
                  : gHover       ? Color{.11f, .23f, .28f, .52f}
                                 : Color{.04f, .09f, .13f, .24f});
        if (state.graphics || gHover)
            mesh.rect(gx * scale, gy * scale, gs * scale, (state.graphics ? 2.f : 1.f) * scale,
                      mint.alpha(state.graphics ? .9f : .5f));
        V2 gc{(gx + gs * .5f) * scale, (gy + gs * .5f) * scale};
        Color gCol = (state.graphics || gHover) ? bright : muted.alpha(.85f);
        for (int k = 0; k < 8; k++) {
            float ang = k * (pi * .25f);
            V2 dir{std::cos(ang), std::sin(ang)};
            mesh.line(gc + dir * (4.6f * scale), gc + dir * (7.6f * scale), 2.1f * scale, gCol);
        }
        mesh.disc(gc, 5.4f * scale, 5.4f * scale, gCol, gCol, 0, 16);
        mesh.disc(gc, 2.5f * scale, 2.5f * scale, Color{.012f, .026f, .036f, .98f},
                  Color{.012f, .026f, .036f, .98f}, 0, 14);
        buttons.push_back({gx * scale, gy * scale, gs * scale, gs * scale, UiAction::Graphics, 0});
    }
    std::string hintLeft =
        wreckMode ? "LMB  next shot     RMB  auto / wreck     SCROLL  zoom     MMB  orbit"
        : travelling ? "LMB  next shot     RMB  auto / chase     SCROLL  zoom     MMB  orbit"
        : state.biome == silverTide ? "LMB  feed     RMB  scatter     SCROLL  zoom     MMB  pan"
                                    : "LMB  inspect / feed     RMB  tap glass     SCROLL  zoom     MMB  pan";
    text(hintLeft, 36, h - 21, 10, muted, 0, .15f);
    float hintLeftEnd = 36.f + textWidth(hintLeft, 10, 0, .15f) + 22.f;
    static constexpr std::array<const char *, 3> rightHintCandidates = {
        "B  biome    K  ecosystem    A  acoustics    M  mute    T  cycle    SPACE  pause    H  help    TAB  immerse    F11  fullscreen",
        "B  biome   K  studio   A  audio   M  mute   T  cycle   SPACE  pause   H  help   TAB  hide",
        "B  biome   K  studio   M  mute   T  cycle   H  help   TAB  hide"};
    for (const char *cand : rightHintCandidates) {
        float rw = textWidth(cand, 10, 0, .15f);
        if (rightEdge - rw >= hintLeftEnd) {
            text(cand, rightEdge - rw, h - 21, 10, muted, 0, .15f);
            break;
        }
    }
    bool modalOpen =
        state.customizer || state.acoustics || state.graphics || state.cyclePanel || state.help;
    bool rightOverlayOpen = modalOpen || state.paletteEditor;
    if (!rightOverlayOpen && state.selected >= 0 && state.selected < int(sim.creatures.size())) {
        auto &c = sim.creatures[size_t(state.selected)];
        const CreatureGroup *group = c.groupId ? sim.findGroup(c.groupId) : nullptr;
        Color accentCol = group ? paletteSwatch(state.palette, group->colorSlot)
                                : paletteSwatch(state.palette, speciesSpec(c.species).defaultColorSlot);
        float x = w - 270, y = 145;
        mesh.rect((x - 16) * scale, (y - 13) * scale, 250 * scale, 158 * scale,
                  Color{.008f, .021f, .03f, .8f});
        mesh.rect((x - 16) * scale, (y - 13) * scale, 2 * scale, 158 * scale, accentCol.alpha(.75f));
        text("OBSERVING / " + std::to_string(c.id), x, y, 10, muted, 0, 1.1f);
        text(group ? groupName(*group) : std::string(speciesSpec(c.species).name), x, y + 23, 15, bright);
        auto cephBehaviour = [&]() -> std::string {
            if (c.species == Species::Squid) {
                switch (c.cephMode) {
                case CephMode::FinHover:
                    return "Fin-sculling / hovering";
                case CephMode::BiDirCruise:
                    return "Fin-sculling glide";
                case CephMode::MantleJet:
                    return "Mantle jet pulse";
                case CephMode::InkDart:
                    return "Ink cloud escape";
                default:
                    return "Chromatophore signalling";
                }
            }
            if (sim.biome == 3 && c.cephMode != CephMode::InkEscape) {
                for (const auto &den : sim.dens) {
                    if (den.owner != c.id)
                        continue;
                    if (den.phase == LairDen::Phase::Returning)
                        return "Returning to its den";
                    if (den.phase == LairDen::Phase::Tending)
                        return den.carrying() ? "Moving a shell" : "Tending the den";
                }
            }
            switch (c.cephMode) {
            case CephMode::BenthicWalk:
                return "Walking the seabed";
            case CephMode::RockClimb:
                return "Climbing reef rock";
            case CephMode::GlassClimb:
                return c.surfaceKind == SurfaceKind::IceCeiling  ? "Crawling underside of ice"
                       : c.surfaceKind == SurfaceKind::CaveCeiling ? "Hanging under cave overhang"
                                                                   : "Climbing tank glass";
            case CephMode::JetSwim:
                return "Mantle jet propulsion";
            case CephMode::ParachuteDrift:
                return "Scanning / floating curiously";
            case CephMode::PerchCamouflage:
                return c.camoBlend > .55f ? "Camouflaged into rock"
                       : c.skinPlayEnergy > .2f ? "Resting / shifting colours"
                                                : "Resting on substrate";
            case CephMode::CuriosityProbe:
                return c.skinPlayEnergy > .2f ? "Probing / shifting colours" : "Probing with arm tips";
            case CephMode::InkEscape:
                return "Ink decoy & vanish camo";
            default:
                return c.skinPlayEnergy > .2f ? "Shifting skin colours" : "Exploring the habitat";
            }
        };
        std::string behavior =
            c.cooldown > 0                                       ? "Recycling into the habitat"
            : (c.species == Species::Squid || c.species == Species::Octopus) ? cephBehaviour()
            : c.hideTime > 0 && length(c.destination - c.p) < 42.f ? "Sheltering among roots"
            : c.fear > .2f                                       ? "Seeking shelter"
            : c.species == Species::Shoal && c.feedingMemory > 0 ? "Excited / feeding bloom"
            : c.species == Species::Hunter ? (c.target < 0       ? "Searching / sensing prey"
                                              : c.activity > .4f ? "Pursuit burst"
                                                                 : "Tracking / drifting")
            : c.species == Species::Medusa
                ? (c.swimDrive < .2f ? "Settling / recovering" : "Pulsing / drifting")
            : c.species == Species::Shrimp
                ? (c.swimming ? "Tail flick / relocating" : "Grazing / fanning swimmerets")
            : c.species == Species::Angelfish
                ? (c.target >= 0 && c.modeTimer > 0.f ? "Chasing smaller fish"
                   : c.feedingMemory > 0.f            ? "Nipping at feeding bloom"
                   : c.reefMode == ReefMode::Browse   ? "Grazing at the coral"
                   : c.reefMode == ReefMode::ApproachCoral ? "Approaching coral"
                                                           : "Stately reef gliding")
            : c.species == Species::Lyretail
                ? (c.target >= 0 && c.modeTimer > 0.f ? "Chasing smaller fish"
                   : c.feedingMemory > 0.f            ? "Swooping at feeding bloom"
                   : c.reefMode == ReefMode::Follow   ? "Swimming in formation"
                   : c.activity > .55f                ? "Flourish surge / flaring veil"
                                                      : "Streaming / gliding")
            : c.species == Species::Ribbon ? "Following nutrient traces"
            : c.species == Species::Snook  ? (c.fear > .35f            ? "Darting from danger"
                                              : c.swimDrive > .48f     ? "Powering through the channel"
                                              : c.activity > .35f      ? "Prowling near a shoal"
                                                                       : "Gliding in the current")
            : c.species == Species::Eel ? (c.eelMode == EelMode::Rest ? "Resting on the seabed"
                                         : c.eelMode == EelMode::Approach ? "Approaching the skeleton"
                                         : c.eelMode == EelMode::Explore ? "Exploring the rib cage"
                                         : c.eelMode == EelMode::Descend ? "Settling towards the bed"
                                         : c.eelMode == EelMode::Glide ? "Gliding onto the sand"
                                         : c.eelMode == EelMode::Crawl ? "Wriggling along the sand"
                                         : c.eelMode == EelMode::Rise ? "Lifting off the seabed"
                                         : "Weaving through the current")
                                           : (c.gait == FishGait::Dart    ? "Darting / turning"
                                              : c.gait == FishGait::Coast ? "Coasting / sensing"
                                                                          : "Schooling / foraging");
        if (c.species == Species::Shoal && group && group->schooling != SchoolingProfile::Natural)
            behavior += " (" + std::string(schoolingNames[size_t(group->schooling)]) + ")";
        text(behavior, x, y + 47, 12, muted);
        text("ENERGY", x, y + 77, 9, faint, 0, 1.3f);
        mesh.rect(x * scale, (y + 94) * scale, 214 * scale, 3 * scale, Color{.12f, .23f, .25f, .6f});
        mesh.rect(x * scale, (y + 94) * scale, 214 * scale * c.energy, 3 * scale, mint.alpha(.7f));
        text("SPEED  " + std::to_string(int(length(c.v))) + "    AGE  " + std::to_string(int(c.age)) + "s", x,
             y + 111, 10, muted, 2);
    } else if (!modalOpen && wreckMode) {
        readout("HABITAT  11 / SHIPWRECK", 37, 153, 9, secondary, 0, 1.2f);
        readout("MV HEBAT ALLAH", 37, 178, 10, mint, 0, 1.1f);
        readout(std::to_string(sim.wreck.sharks.size()) + (sim.wreck.sharks.size() == 1 ? " shark" : " sharks") +
                    "   " + std::to_string(sim.wreck.fish.size()) + " reef fish",
                37, 194, 17, bright, 2);
    } else if (!modalOpen && state.biome == openVoyage) {
        readout("HABITAT  10 / OPEN VOYAGE", 37, 153, 9, secondary, 0, 1.2f);
        readout("GREEN SEA TURTLE", 37, 178, 10, mint, 0, 1.1f);
        readout(std::to_string(int(sim.journey.swimmer.speed * 100)) + " cm/s", 37, 194, 17, bright, 2);
    } else if (!modalOpen) {
        const char *habTag = state.biome == 1   ? "HABITAT  02 / SUBGLACIAL VAULT"
                             : state.biome == 2 ? "HABITAT  03 / SULPHUR SPIRES"
                             : state.biome == 3 ? "HABITAT  04 / KRAKEN'S LAIR"
                             : state.biome == 4 ? "HABITAT  05 / SUNLIT REEF"
                             : state.biome == 5 ? "HABITAT  06 / KELP FOREST"
                             : state.biome == 6 ? "HABITAT  07 / WHALE FALL"
                             : state.biome == 7 ? "HABITAT  08 / MANGROVE ROOTS"
                             : state.biome == silverTide ? "HABITAT  09 / SILVER TIDE"
                                                : "HABITAT  01 / PELAGIC GARDEN";
        text(habTag, 37, 153, 9, faint, 0, 1.2f);
        text("CURRENT", 37, 178, 9, muted, 0, 1.1f);
        text(std::to_string(int(length(sim.current({900, 550})))) + " cm/s", 37, 192, 17, bright, 2);
        text("NUTRIENT SATURATION", 37, 224, 9, muted, 0, .8f);
        mesh.rect(37 * scale, 244 * scale, 104 * scale, 2 * scale, muted.alpha(.22f));
        mesh.rect(37 * scale, 244 * scale, 104 * scale * clamp(sim.stats.food), 2 * scale, mint.alpha(.65f));
    }
    if (!state.notice.empty() && state.noticeAlpha > .01f) {
        float a = clamp(state.noticeAlpha);
        float tw = textWidth(state.notice, 12.f);
        float pillW = std::min(w - 72.f, tw + 28.f);
        float pillH = 28.f;
        float nx = bottomPopoverOpen ? std::max(36.f, w - 36.f - pillW) : 36.f;
        float ny = by - 42.f;
        mesh.rect(nx * scale, ny * scale, pillW * scale, pillH * scale, Color{.008f, .022f, .032f, .86f * a});
        mesh.rect(nx * scale, ny * scale, 2.5f * scale, pillH * scale, mint.alpha(.92f * a));
        mesh.line({nx * scale, ny * scale}, {(nx + pillW) * scale, ny * scale}, scale,
                  Color{.28f, .52f, .54f, .34f * a});
        mesh.line({nx * scale, (ny + pillH) * scale}, {(nx + pillW) * scale, (ny + pillH) * scale}, scale,
                  Color{.28f, .52f, .54f, .34f * a});
        mesh.line({(nx + pillW) * scale, ny * scale}, {(nx + pillW) * scale, (ny + pillH) * scale}, scale,
                  Color{.28f, .52f, .54f, .34f * a});
        text(state.notice, nx + 14.f, ny + 7.f, 12.f, bright.alpha(a));
    }
    if (state.customizer) {
        // Fit the entire inspector between the HUD strips, including the
        // schooling controls at large interface scales.
        constexpr float pw = 1040.f, ph = 578.f;
        float previousScale = scale;
        float top = 114 * scale, bottom = (by - 14) * scale;
        scale = std::min({scale, (camera.width - 20.f) / pw, (bottom - top) / ph});
        float px = (camera.width / scale - pw) * .5f;
        float py = ((top + bottom) / scale - ph) * .5f;
        // Match the bottom bar's translucent glass feel so the live tank stays visible behind it.
        Color panelBg{.008f, .02f, .029f, .68f}, border{.28f, .52f, .54f, .34f};
        mesh.rect(px * scale, py * scale, pw * scale, ph * scale, panelBg);
        mesh.rect(px * scale, py * scale, pw * scale, 1.5f * scale, mint.alpha(.7f));
        mesh.line({px * scale, (py + ph) * scale}, {(px + pw) * scale, (py + ph) * scale}, scale, border);
        mesh.line({px * scale, py * scale}, {px * scale, (py + ph) * scale}, scale, border);
        mesh.line({(px + pw) * scale, py * scale}, {(px + pw) * scale, (py + ph) * scale}, scale, border);
        panels.push_back({px * scale, py * scale, pw * scale, ph * scale});

        // Header row
        float splitX = px + pw * .41f;
        float leftW = splitX - (px + 28) - 22;
        float rx = splitX + 28, rw = pw - (rx - px) - 28;
        text("ECOSYSTEM STUDIO", px + 28, py + 15, 11.5f, mint, 0, 2.0f);
        text("Shape the habitat", px + 26, py + 32, 29, bright, 1);
        bool tide = state.biome == silverTide;
        std::string popSummary = wreckMode
                                     ? std::to_string(sim.wreck.sharks.size()) + " SHARKS  " +
                                           std::to_string(sim.wreck.fish.size()) + " FISH"
                                 : travelling ? "1 TURTLE"
                                 : tide       ? std::to_string(sim.sardines.size()) + " SARDINES"
                                              : std::to_string(sim.creatures.size()) + " / " +
                                                    std::to_string(Simulation::maxCreatures) + " LIFE";
        text(popSummary, rx + rw - (wreckMode ? 458.f : 434.f), py + 35, 13.f, muted, 2);
        button(rx + rw - 292, py + 25, 100, "DEFAULTS", UiAction::ResetBiomeDefaults, false, 0, 32, 14,
               mint.alpha(.75f), 12.5f);
        button(rx + rw - 184, py + 25, 84, state.unsavedChanges ? "SAVE *" : "SAVE", UiAction::SaveTank,
               state.unsavedChanges, 0, 32, state.unsavedChanges ? 15.f : 21.f, mint.alpha(.9f), 13.f);
        button(rx + rw - 92, py + 25, 92, "CLOSE", UiAction::CloseCustomize, false, 0, 32, 18,
               mint.alpha(.7f), 13.f);
        mesh.line({(px + 26) * scale, (py + 76) * scale}, {(px + pw - 26) * scale, (py + 76) * scale}, scale,
                  border);

        // Environment strip: Biome & Colour Palette (Acoustics has its own dedicated panel)
        bool studioDropdownOpen = (state.biomeMenu >= 0 && state.biomeMenuInStudio) ||
                                  (state.paletteMenu >= 0 && state.paletteMenuInStudio);
        bool savedHover = hoverActive;
        if (studioDropdownOpen)
            hoverActive = false;
        const auto &activeBiome = biomes[size_t(std::clamp(state.biome, 0, int(biomes.size()) - 1))];
        text("BIOME", px + 28, py + 86, 11.5f, muted, 0, 1.3f);
        button(px + 28, py + 104, 30, "<", UiAction::PreviousBiome, false, 0, 32, 10, mint.alpha(.7f), 13.f);
        {
            float bx = px + 62.f, bw = leftW - 68.f;
            bool bOpen = state.biomeMenu >= 0 && state.biomeMenuInStudio;
            bool bHov = !studioDropdownOpen && isHovered(bx, py + 104.f, bw, 32.f);
            mesh.rect(bx * scale, (py + 104) * scale, bw * scale, 32 * scale,
                      bOpen  ? Color{.14f, .31f, .33f, .52f}
                      : bHov ? Color{.10f, .22f, .27f, .50f}
                             : Color{.06f, .13f, .17f, .38f});
            if (bOpen || bHov)
                mesh.rect(bx * scale, (py + 135) * scale, bw * scale, scale,
                          mint.alpha(bOpen ? .85f : .45f));
            text(std::string(activeBiome.name), bx + 14.f, py + 111, 14, bright);
            drawChevron(bx + bw - 14.f, py + 120.f, bOpen, bOpen ? mint : muted);
            buttons.push_back({bx * scale, (py + 104) * scale, bw * scale, 32 * scale,
                               UiAction::ToggleBiomeMenu, 1});
        }
        button(px + 28 + leftW - 30, py + 104, 30, ">", UiAction::NextBiome, false, 0, 32, 10,
               mint.alpha(.7f), 13.f);

        text("COLOUR PALETTE", rx, py + 86, 11.5f, muted, 0, 1.3f);
        button(rx, py + 104, 30, "<", UiAction::PreviousPalette, false, 0, 32, 10, mint.alpha(.7f), 13.f);
        {
            float bx = rx + 34.f, bw = rw - 68.f;
            bool pOpen = state.paletteMenu >= 0 && state.paletteMenuInStudio;
            bool pHov = !studioDropdownOpen && isHovered(bx, py + 104.f, bw, 32.f);
            mesh.rect(bx * scale, (py + 104) * scale, bw * scale, 32 * scale,
                      pOpen  ? Color{.14f, .31f, .33f, .52f}
                      : pHov ? Color{.10f, .22f, .27f, .50f}
                             : Color{.06f, .13f, .17f, .38f});
            if (pOpen || pHov)
                mesh.rect(bx * scale, (py + 135) * scale, bw * scale, scale,
                          mint.alpha(pOpen ? .85f : .45f));
            mesh.disc({(bx + 14.f) * scale, (py + 120.f) * scale}, 4.f * scale, 4.f * scale, mint,
                      mint.alpha(.25f), 0, 12);
            text(std::string(paletteAt(state.palette).name), bx + 26.f, py + 111, 14, bright);
            drawChevron(bx + bw - 14.f, py + 120.f, pOpen, pOpen ? mint : muted);
            buttons.push_back({bx * scale, (py + 104) * scale, bw * scale, 32 * scale,
                               UiAction::TogglePaletteMenu, 1});
        }
        button(rx + rw - 30, py + 104, 30, ">", UiAction::NextPalette, false, 0, 32, 10, mint.alpha(.7f), 13.f);

        mesh.line({(px + 26) * scale, (py + 150) * scale}, {(px + pw - 26) * scale, (py + 150) * scale}, scale,
                  border);
        mesh.line({splitX * scale, (py + 160) * scale}, {splitX * scale, (py + ph - 18) * scale}, scale,
                  border);

        // Count instances per species so repeated species show #1, #2 cleanly.
        std::array<int, speciesCount> speciesTotals{};
        for (const auto &g : sim.groups)
            speciesTotals[size_t(g.species)]++;
        std::array<int, speciesCount> speciesOrdinal{};
        std::vector<int> ordinals(sim.groups.size(), 1);
        for (size_t i = 0; i < sim.groups.size(); i++)
            ordinals[i] = ++speciesOrdinal[size_t(sim.groups[i].species)];

        // Left column tab strip: Active Groups vs Saved Tanks
        std::string groupsTabLabel = wreckMode  ? "HABITAT"
                                   : travelling ? "SUBJECT"
                                                : "GROUPS (" + std::to_string(sim.groups.size()) + ")";
        std::string tanksTabLabel = "TANKS (" + std::to_string(state.savedTanks.size()) + ")";
        button(px + 28, py + 160, 126, groupsTabLabel.c_str(), UiAction::StudioTabGroups, state.studioTab == 0,
               0, 28, 12, mint.alpha(.85f), 12.f);
        button(px + 160, py + 160, 116, tanksTabLabel.c_str(), UiAction::StudioTabTanks, state.studioTab == 1,
               0, 28, 12, mint.alpha(.85f), 12.f);

        constexpr int perPage = 6;
        if (state.studioTab == 0) {
            int totalPages = std::max(1, (int(sim.groups.size()) + perPage - 1) / perPage);
            int page = std::clamp(state.groupPage, 0, totalPages - 1);
            if (totalPages > 1) {
                float navX = px + 28 + leftW - 92;
                button(navX, py + 161, 26, "<", UiAction::GroupPagePrev, false, 0, 26, 8, mint.alpha(.7f),
                       12.f);
                text(std::to_string(page + 1) + "/" + std::to_string(totalPages), navX + 32, py + 166, 11.5f,
                     muted, 2);
                button(navX + 66, py + 161, 26, ">", UiAction::GroupPageNext, false, 0, 26, 8, mint.alpha(.7f),
                       12.f);
            }
            int startIdx = page * perPage;
            int endIdx = std::min(int(sim.groups.size()), startIdx + perPage);
            for (int idx = startIdx; idx < endIdx; idx++) {
                const auto &g = sim.groups[size_t(idx)];
                float ry = py + 198 + (idx - startIdx) * 41;
                bool isSel = g.id == state.selectedGroup;
                bool gHov = isHovered(px + 28, ry, leftW, 35);
                Color gCol = paletteSwatch(state.palette, g.colorSlot);
                mesh.rect((px + 28) * scale, ry * scale, leftW * scale, 35 * scale,
                          isSel  ? Color{.14f, .29f, .33f, .56f}
                          : gHov ? Color{.09f, .19f, .24f, .46f}
                                 : Color{.05f, .11f, .15f, .32f});
                if (isSel)
                    mesh.rect((px + 28) * scale, ry * scale, 3.f * scale, 35 * scale, gCol.alpha(.95f));
                mesh.disc({(px + 46) * scale, (ry + 17.5f) * scale}, 5.5f * scale, 5.5f * scale, gCol,
                          gCol.alpha(.22f), 0, 14);
                std::string label = groupName(g);
                if (speciesTotals[size_t(g.species)] > 1)
                    label += " #" + std::to_string(ordinals[size_t(idx)]);
                text(label, px + 60, ry + 10, 13.f, isSel ? bright : muted, 0, .3f);
                bool showDepth = supportsDepthPreference(state.biome, g.species) &&
                                 g.depthPreference != DepthPreference::Natural;
                if (speciesSpec(g.species).supportsSchooling && g.schooling != SchoolingProfile::Natural)
                    text(std::string(schoolingNames[size_t(g.schooling)]), px + 28 + leftW - (showDepth ? 168 : 104), ry + 12,
                         10.f, muted, 0, .4f);
                if (showDepth)
                    text(std::string(depthNames[size_t(g.depthPreference)]), px + 28 + leftW - 104, ry + 12,
                         10.f, gCol, 0, .4f);
                text(std::to_string(g.count), px + 28 + leftW - (tide ? 51 : 36), ry + 9, 14.5f,
                     isSel ? bright : muted, 2);
                buttons.push_back(
                    {(px + 28) * scale, ry * scale, leftW * scale, 35 * scale, UiAction::SelectGroup, int(g.id)});
            }
            if (!travelling && sim.groups.empty())
                text("No active species yet.", px + 36, py + 220, 13.5f, muted);

            if (wreckMode) {
                const auto &wp = sim.wreck.population;
                text("BLACKTIP REEF SHARKS", px + 28, py + 198, 11.5f, mint, 0, 1.3f);
                text("SHARK COUNT", px + 28, py + 219, 11.f, muted, 0, 1.2f);
                text("(0 - " + std::to_string(shipwreck::kMaxSharks) + ")", px + 132, py + 219, 11.f, faint);
                text(std::to_string(wp.sharkCount), px + 28 + leftW - 34, py + 215, 16.5f, bright, 2);
                slider(px + 28, py + 242, leftW, float(wp.sharkCount) / float(shipwreck::kMaxSharks),
                       UiAction::WreckSharkCount, mint);

                text("SHARK SIZE", px + 28, py + 271, 11.f, muted, 0, 1.2f);
                std::ostringstream ssz;
                ssz << std::fixed << std::setprecision(2) << wp.sharkSize << "x";
                text(ssz.str(), px + 28 + leftW - 56, py + 267, 15.5f, bright, 2);
                float sharkSizeT = (wp.sharkSize - 0.65f) / (1.45f - 0.65f);
                slider(px + 28, py + 294, leftW, sharkSizeT, UiAction::WreckSharkSize, mint);

                int heroes = sim.wreck.heroSharkCount();
                int distant = sim.wreck.distantSharkCount();
                std::string splitNote = wp.sharkCount == 0
                                            ? "No sharks patrolling the wreck."
                                            : std::to_string(heroes) + " patrolling hull, " +
                                                  std::to_string(distant) + " in high water.";
                text(splitNote, px + 28, py + 317, 11.5f, muted);

                mesh.line({(px + 28) * scale, (py + 340) * scale}, {(px + 28 + leftW) * scale, (py + 340) * scale},
                          scale, border);
                text("CINEMATIC VIEWS", px + 28, py + 352, 11.5f, mint, 0, 1.2f);
                text("Shots the automatic director may use.", px + 28, py + 370, 11.5f, muted);
                constexpr const char *wreckViewLabels[] = {"WRECK", "OVERHEAD", "SHARK", "LOOKOUT", "BOW", "FLY-BY"};
                float gap = 8.f, bw = (leftW - gap) * .5f;
                for (int i = 0; i < int(voyage::Shot::Count); ++i) {
                    bool on = directorTuning.viewEnabled(voyage::Shot(i));
                    std::string label = std::string(on ? "ON   " : "OFF  ") + wreckViewLabels[i];
                    button(px + 28 + float(i % 2) * (bw + gap), py + 394 + float(i / 2) * 38.f, bw, label.c_str(),
                           UiAction::VoyageViewToggle, on, i, 30, 12, mint.alpha(on ? .9f : .45f), 11.5f);
                }
                text("Click to switch shots. Scroll to zoom. Middle-drag to orbit.", px + 28, py + 518, 10.5f, faint);
                text("Save this tank to keep shark, fish and camera edits.", px + 28, py + 536, 10.5f, faint);
            } else if (travelling) {
                text("GREEN SEA TURTLE", px + 28, py + 220, 14, mint, 0, 1.2f);
                text("A solo journey over the reef.", px + 28, py + 250, 13, muted);
            } else if (tide) {
                text("ONE OPEN-WATER SHOAL", px + 28, py + 278, 11, mint, 0, 1.2f);
                text("Tap the glass to part the school.", px + 28, py + 304, 13, muted);
                text("Drop food to draw the fish together.", px + 28, py + 326, 13, muted);
                text("Scroll to swim closer.", px + 28, py + 348, 13, muted);
            } else {
                text("+ ADD GROUP TO TANK", px + 28, py + 444, 11, muted, 0, 1.2f);
                constexpr int cols = 4;
                float chipGap = 5;
                float chipW = (leftW - chipGap * (cols - 1)) / cols, chipH = 26;
                int chipIndex = 0;
                for (int i = 0; i < speciesCount; i++) {
                    if (Species(i) == Species::Sardine)
                        continue;
                    int rIdx = chipIndex / cols, cIdx = chipIndex % cols;
                    ++chipIndex;
                    float cx = px + 28 + cIdx * (chipW + chipGap);
                    float cy = py + 463 + rIdx * (chipH + chipGap);
                    std::string chip = "+ " + std::string(speciesCatalog[size_t(i)].shortName);
                    button(cx, cy, chipW, chip.c_str(), UiAction::AddSpecies, false, i, chipH, 8,
                           mint.alpha(.7f), 10.8f);
                }
            }
        } else {
            // Saved Tanks list (built-in Default + user-saved .tank files)
            int totalPages = std::max(1, (int(state.savedTanks.size()) + perPage - 1) / perPage);
            int page = std::clamp(state.tankPage, 0, totalPages - 1);
            if (totalPages > 1) {
                float navX = px + 28 + leftW - 92;
                button(navX, py + 161, 26, "<", UiAction::TankPagePrev, false, 0, 26, 8, mint.alpha(.7f),
                       12.f);
                text(std::to_string(page + 1) + "/" + std::to_string(totalPages), navX + 32, py + 166, 11.5f,
                     muted, 2);
                button(navX + 66, py + 161, 26, ">", UiAction::TankPageNext, false, 0, 26, 8, mint.alpha(.7f),
                       12.f);
            }
            int activeTankIdx = -1;
            int startIdx = page * perPage;
            int endIdx = std::min(int(state.savedTanks.size()), startIdx + perPage);
            for (size_t i = 0; i < state.savedTanks.size(); i++)
                if (state.savedTanks[i].id == state.activeTankId)
                    activeTankIdx = int(i);
            for (int idx = startIdx; idx < endIdx; idx++) {
                const auto &tk = state.savedTanks[size_t(idx)];
                float ry = py + 198 + (idx - startIdx) * 41;
                bool isSel = tk.id == state.activeTankId;
                bool tHov = isHovered(px + 28, ry, leftW, 35);
                Color tCol = paletteAt(tk.palette).accent;
                mesh.rect((px + 28) * scale, ry * scale, leftW * scale, 35 * scale,
                          isSel  ? Color{.14f, .29f, .33f, .56f}
                          : tHov ? Color{.09f, .19f, .24f, .46f}
                                 : Color{.05f, .11f, .15f, .32f});
                if (isSel)
                    mesh.rect((px + 28) * scale, ry * scale, 3.f * scale, 35 * scale, tCol.alpha(.95f));
                mesh.disc({(px + 46) * scale, (ry + 17.5f) * scale}, 5.5f * scale, 5.5f * scale, tCol,
                          tCol.alpha(.22f), 0, 14);
                text(tk.name, px + 60, ry + 10, 13.f, isSel ? bright : muted, 0, .25f);
                int totalLife = 0;
                if (tk.biome == shipwreckBiome)
                    totalLife = tk.wreckPopulation.sharkCount + tk.wreckPopulation.fishCount;
                else if (tk.biome == openVoyage)
                    totalLife = 1;
                else
                    for (const auto &g : tk.groups)
                        totalLife += g.count;
                if (tk.builtin)
                    text("BUILT-IN", px + 28 + leftW - 110, ry + 12, 9.5f, faint, 0, .5f);
                text(std::to_string(totalLife), px + 28 + leftW - (tide ? 51 : 42), ry + 9, 13.5f,
                     isSel ? bright : muted, 2);
                buttons.push_back(
                    {(px + 28) * scale, ry * scale, leftW * scale, 35 * scale, UiAction::LoadTank, idx});
            }
            text("SAVED TANK SLOTS", px + 28, py + 458, 11, muted, 0, 1.2f);
            bool canDelete =
                activeTankIdx >= 0 && !state.savedTanks[size_t(activeTankIdx)].builtin;
            float btnW = (leftW - 16) / 3.f;
            button(px + 28, py + 480, btnW, canDelete ? "UPDATE" : "SAVE SLOT", UiAction::SaveTank, false, 0,
                   32, 12, mint.alpha(.85f), 12.f);
            button(px + 28 + btnW + 8, py + 480, btnW, "+ SAVE NEW", UiAction::SaveNewTank, false, 0, 32, 10,
                   mint.alpha(.85f), 12.f);
            if (canDelete) {
                button(px + 28 + (btnW + 8) * 2, py + 480, btnW, "DELETE", UiAction::DeleteTank, false,
                       activeTankIdx, 32, 18, Color{1, .45f, .35f, .85f}, 12.f);
                mesh.rect((px + 28 + (btnW + 8) * 2) * scale, (py + 511) * scale, btnW * scale, scale,
                          Color{1, .48f, .38f, .45f});
            }
            text(state.unsavedChanges
                     ? "Unsaved edits reset on biome switch or restart. Click SAVE to keep."
                     : "Biomes open at defaults unless you save a tank slot (.tank text).",
                 px + 28, py + 526, 10.5f, faint);
        }

        // Right column: Selected group inspector
        const CreatureGroup *sel = sim.findGroup(state.selectedGroup);
        if (wreckMode) {
            const auto &wp = sim.wreck.population;
            Color fishCol = paletteSwatch(state.palette, 1);
            mesh.disc({(rx + 8) * scale, (py + 178) * scale}, 6.5f * scale, 6.5f * scale, fishCol,
                      fishCol.alpha(.22f), 0, 16);
            text("Sheltering Reef Fish", rx + 24, py + 164, 21, bright);
            text("Anthias, glassy sweepers and chromis around MV Hebat Allah", rx, py + 192, 12.f, muted);

            // 1. Fish count slider
            text("FISH COUNT", rx, py + 224, 11.5f, muted, 0, 1.3f);
            text("(0 - " + std::to_string(shipwreck::kMaxFishCount) + ")", rx + 106, py + 224, 11.5f, faint);
            text(std::to_string(wp.fishCount), rx + rw - 54, py + 220, 18, bright, 2);
            slider(rx, py + 250, rw, float(wp.fishCount) / float(shipwreck::kMaxFishCount),
                   UiAction::WreckFishCount, fishCol);

            // 2. Fish size slider
            text("FISH SIZE", rx, py + 292, 11.5f, muted, 0, 1.3f);
            text("natural mix around target", rx + 96, py + 292, 11.5f, faint);
            std::ostringstream fsz;
            fsz << std::fixed << std::setprecision(2) << wp.fishSize << "x";
            text(fsz.str(), rx + rw - 62, py + 288, 17, bright, 2);
            float fishSizeT = (wp.fishSize - 0.70f) / (1.50f - 0.70f);
            slider(rx, py + 318, rw, fishSizeT, UiAction::WreckFishSize, fishCol);

            // 3. Species mix
            text("SPECIES MIX", rx, py + 362, 11.5f, muted, 0, 1.3f);
            constexpr std::array<const char *, 4> mixLabels = {"Mixed", "Anthias", "Sweepers", "Chromis"};
            constexpr std::array<const char *, 4> mixDesc = {
                "Natural Red Sea mix of anthias, bronze sweepers and turquoise chromis.",
                "Vivid copper-gold lyretail anthias swirling above the holds and masts.",
                "Translucent bronze-silver glassy sweepers flashing inside dark steel cavities.",
                "Iridescent blue-green chromis shimmering in the sun shafts.",
            };
            float mixW = (rw - 24.f) / 4.f;
            for (int i = 0; i < 4; ++i) {
                float pad = (mixW - textWidth(mixLabels[size_t(i)], 13, 0, .35f)) * .5f;
                button(rx + float(i) * (mixW + 8.f), py + 384, mixW, mixLabels[size_t(i)], UiAction::WreckFishMix,
                       int(wp.fishMix) == i, i, 34, pad, fishCol.alpha(.85f), 13.f);
            }
            text(mixDesc[size_t(std::clamp(int(wp.fishMix), 0, 3))], rx, py + 428, 12.f, muted);

            // 4. Shelter behaviour
            text("SHELTER BEHAVIOUR", rx, py + 462, 11.5f, muted, 0, 1.3f);
            constexpr std::array<const char *, 3> behLabels = {"Natural", "Bold", "Sheltered"};
            constexpr std::array<const char *, 3> behDesc = {
                "Spill out into sunbeams when clear and dart into dark holds as sharks pass.",
                "Venture wider into open light and recover quickly after a shark glides past.",
                "Stay tighter to the steel eaves and compress deep into shadow at any approach.",
            };
            float behW = (rw - 16.f) / 3.f;
            for (int i = 0; i < 3; ++i) {
                float pad = (behW - textWidth(behLabels[size_t(i)], 13, 0, .35f)) * .5f;
                button(rx + float(i) * (behW + 8.f), py + 484, behW, behLabels[size_t(i)], UiAction::WreckFishBehavior,
                       int(wp.fishBehavior) == i, i, 34, pad, fishCol.alpha(.85f), 13.f);
            }
            text(behDesc[size_t(std::clamp(int(wp.fishBehavior), 0, 2))], rx, py + 528, 12.f, muted);
        } else if (travelling) {
            text("CAMERA", rx, py + 172, 12, mint, 0, 1.2f);
            text("Left click to change shots. Right click for chase or automatic shots.", rx, py + 208, 13, muted);
            text("Scroll to zoom. Hold the middle button and drag to orbit.", rx, py + 234, 13, muted);
            text("Save this tank to remember the camera mode and pacing.", rx, py + 260, 13, muted);
            text("CINEMATIC VIEWS", rx, py + 304, 12, mint, 0, 1.2f);
            text("Choose which shots the automatic director may use.", rx, py + 328, 13, muted);
            constexpr const char *voyageViewLabels[] = {"CHASE", "TOP DOWN", "SIDE", "LOW ANGLE", "ORBIT", "FLY-BY"};
            constexpr const char *wreckViewLabels[] = {"WRECK", "OVERHEAD", "SHARK", "LOOKOUT", "BOW", "FLY-BY"};
            const char *const *viewLabels = wreckMode ? wreckViewLabels : voyageViewLabels;
            float gap = 8, bw = (rw - 2 * gap) / 3.f;
            for (int i = 0; i < int(voyage::Shot::Count); ++i) {
                bool on = directorTuning.viewEnabled(voyage::Shot(i));
                std::string label = std::string(on ? "ON   " : "OFF  ") + viewLabels[i];
                button(rx + float(i % 3) * (bw + gap), py + 356 + float(i / 3) * 40, bw, label.c_str(),
                       UiAction::VoyageViewToggle, on, i, 32, 14, mint.alpha(on ? .9f : .45f), 12.f);
            }
        } else if (sel) {
            const auto &spec = speciesSpec(sel->species);
            Color gCol = paletteSwatch(state.palette, sel->colorSlot);
            mesh.disc({(rx + 8) * scale, (py + 178) * scale}, 6.5f * scale, 6.5f * scale, gCol,
                      gCol.alpha(.22f), 0, 16);
            std::string title = groupName(*sel);
            int ord = 0;
            for (size_t i = 0; i < sim.groups.size(); i++)
                if (sim.groups[i].id == sel->id)
                    ord = ordinals[i];
            if (speciesTotals[size_t(sel->species)] > 1 && ord > 0)
                title += " #" + std::to_string(ord);
            text(title, rx + 24, py + 164, 21, bright);
            if (!tide) {
                button(rx + rw - 102, py + 162, 102, "REMOVE", UiAction::RemoveGroup, false, int(sel->id), 32,
                       18, Color{1, .45f, .35f, .85f}, 13.f);
                mesh.rect((rx + rw - 102) * scale, (py + 193) * scale, 102 * scale, scale,
                          Color{1, .48f, .38f, .5f});
            }

            // 1. Primary Colour swatches
            text("PRIMARY COLOUR", rx, py + 214, 11.5f, muted, 0, 1.3f);
            text("from active palette", rx + 148, py + 214, 11.5f, faint);
            for (int slot = 0; slot < paletteSwatchCount; slot++)
                swatch(rx + 18 + slot * 56.f, py + 252, 13.5f, paletteSwatch(state.palette, slot),
                       sel->colorSlot == slot, UiAction::SetGroupColor, slot);

            // Shoals share a row for the two sliders to leave room for the model.
            bool shoal = sel->species == Species::Shoal;
            bool depthControl = supportsDepthPreference(state.biome, sel->species);
            bool compact = shoal && depthControl;
            if (shoal) {
                float modelY = py + (compact ? 280 : 289);
                text("FISH MODEL", rx, modelY, 11.5f, muted, 0, 1.3f);
                float width = (rw - 16) / 3.f;
                for (int i = 0; i < int(fishModelNames.size()); ++i) {
                    auto label = fishModelNames[i];
                    float pad = (width - textWidth(std::string(label), 13, 0, .35f)) * .5f;
                    button(rx + i * (width + 8), modelY + 21, width, label.data(), UiAction::SetGroupFishModel,
                           int(sel->fishModel) == i, i, compact ? 30 : 34, pad, gCol, 13);
                }
            }
            float sliderWidth = shoal ? (rw - 32) * .5f : rw;
            float sizeY = py + (compact ? 345 : 370);
            float countY = shoal ? sizeY : py + 292;
            float sizeX = shoal ? rx + sliderWidth + 32 : rx;
            text(std::string(spec.groupLabel), rx, countY, 11.5f, muted, 0, 1.3f);
            std::string countRange =
                "(" + std::to_string(spec.minCount) + " - " + std::to_string(spec.maxCount) + ")";
            text(countRange, rx + (shoal ? 108 : 124), countY, 11.5f, faint);
            text(std::to_string(sel->count), rx + sliderWidth - (tide ? 58 : 36), countY - 4, 18, bright, 2);
            float countT = spec.maxCount > spec.minCount
                               ? float(sel->count - spec.minCount) / float(spec.maxCount - spec.minCount)
                               : 0.f;
            slider(rx, countY + 26, sliderWidth, countT, UiAction::SetGroupCount, gCol, int(sel->id));

            // 3. Size Guide slider (scales natural range rather than cloning identical sizes)
            text("SIZE GUIDE", sizeX, sizeY, 11.5f, muted, 0, 1.3f);
            if (!shoal)
                text("natural mix around target", rx + 108, py + 370, 11.5f, faint);
            std::ostringstream sz;
            sz << std::fixed << std::setprecision(2) << sel->sizeGuide << "x";
            text(sz.str(), rx + rw - 62, sizeY - 4, 17, bright, 2);
            float sizeT = (sel->sizeGuide - spec.minSize) / std::max(.001f, spec.maxSize - spec.minSize);
            slider(sizeX, sizeY + 26, sliderWidth, sizeT, UiAction::SetGroupSize, gCol, int(sel->id));

            // 4. Schooling profile (for schooling species)
            if (spec.supportsSchooling) {
                float profileY = py + (compact ? 403 : 450);
                text("SCHOOLING PROFILE", rx, profileY, 11.5f, muted, 0, 1.3f);
                float pillW = (rw - 24) / 4.f;
                for (int p = 0; p < 4; p++) {
                    auto label = schoolingNames[size_t(p)];
                    float pad = (pillW - textWidth(std::string(label), 13, 0, .35f)) * .5f;
                    button(rx + p * (pillW + 8), profileY + 22, pillW, label.data(),
                           UiAction::SetGroupSchooling, int(sel->schooling) == p, p, compact ? 30 : 34,
                           compact ? pad : 14, gCol.alpha(.85f), 13.f);
                }
                constexpr std::array<const char *, 4> desc = {
                    "Balanced foraging clusters with varied coast and dart gaits.",
                    "Synchronized ribbon school with strong alignment and close spacing.",
                    "A wave of rising and dipping fish travels through the shoal.",
                    "Scattered, unhurried reef wanderers with wide personal space.",
                };
                constexpr std::array<const char *, 4> tideDesc = {
                    "The shoal folds from broad waves into loops and twisting streams.",
                    "Sardines swim closer together and match their neighbours more closely.",
                    "Broad waves pass through the shoal, cresting at different depths.",
                    "A slower, wider school spreads out into the surrounding water.",
                };
                text((tide ? tideDesc : desc)[size_t(sel->schooling)], rx, profileY + (compact ? 57 : 70), 12.5f, muted);
            }
            if (depthControl) {
                float depthY = py + (compact ? 484 : 450);
                text("DEPTH PREFERENCE", rx, depthY, 11.5f, muted, 0, 1.3f);
                float width = (rw + 8) / depthNames.size() - 8;
                for (size_t i = 0; i < depthNames.size(); ++i) {
                    auto label = depthNames[i];
                    float pad = (width - textWidth(std::string(label), 13, 0, .35f)) * .5f;
                    button(rx + i * (width + 8), depthY + 22, width, label.data(), UiAction::SetGroupDepth,
                           size_t(sel->depthPreference) == i, int(i), compact ? 30 : 34, pad, gCol, 13);
                }
                constexpr std::array<const char *, 5> descriptions = {
                    "Follows the usual depth and movement for this species.",
                    "Stays close to the glass with a little room to drift.",
                    "Favours the middle distance with gentle movement in depth.",
                    "Stays in the distance, smaller and softened by the water.",
                    "Travels between the foreground and the distant water.",
                };
                text(descriptions[size_t(sel->depthPreference)], rx, depthY + (compact ? 59 : 69), 12.5f, muted);
            } else if (!spec.supportsSchooling) {
                text("BEHAVIOUR", rx, py + 454, 11.5f, muted, 0, 1.3f);
                const char *note =
                    sel->species == Species::Medusa
                        ? "Pulsing drifters with slow axial rotation and trailing tentacles."
                    : sel->species == Species::Hunter
                        ? "Ambush predators patrolling open water in smooth banking arcs."
                    : sel->species == Species::Ribbon
                        ? "Sinuous swimmers tracing nutrient gradients through the water."
                    : sel->species == Species::Eel
                        ? "Weaves around the vents and rests on the seabed at Whale Fall."
                    : sel->species == Species::Squid
                        ? "Bi-directional fin gliders with breathing mantle jets, passing-cloud bioluminescence, and ink."
                    : sel->species == Species::Octopus
                        ? "Surface-walking cephalopods that climb glass and rock, parachute drift, camouflage, and ink."
                    : sel->species == Species::Angelfish
                        ? "Stately multi-coloured reef angels with trailing silk filaments that glide and browse coral."
                    : sel->species == Species::Lyretail
                        ? "Showy tropical reef fish with billowing sail fins and flowing multi-hued lyre tails."
                    : sel->species == Species::Snook
                        ? "Sleek ambush predators that cruise in burst-and-glide passes and scatter nearby shoals."
                        : "Bottom grazers darting between perches with upward tail flicks.";
                text(note, rx, py + 478, 13, muted);
            }
        } else {
            text("Select a group on the left to adjust its colour,", rx, py + 210, 14, muted);
            text("population, size range, or schooling profile.", rx, py + 236, 14, muted);
        }
        hoverActive = savedHover;
        if (state.biomeMenu >= 0 && state.biomeMenuInStudio) {
            float mx = px + 28.f, my = py + 138.f, mw = leftW, itemH = 33.f;
            float mh = itemH * float(biomes.size());
            mesh.rect((mx - 1.f) * scale, (my - 1.f) * scale, (mw + 2.f) * scale, (mh + 2.f) * scale,
                      mint.alpha(.55f));
            mesh.rect(mx * scale, my * scale, mw * scale, mh * scale, Color{.012f, .034f, .048f, .98f});
            panels.push_back({mx * scale, my * scale, mw * scale, mh * scale});
            for (int slot = 0; slot < int(biomes.size()); ++slot) {
                int bIdx = state.cycle.order[size_t(slot)];
                float iy = my + float(slot) * itemH;
                bool isCur = bIdx == state.biome;
                bool isHi = state.biomeMenu == slot || isHovered(mx, iy, mw, itemH);
                Color bAccent = paletteAt(biomes[size_t(bIdx)].defaultPalette).accent;
                if (isHi || isCur)
                    mesh.rect(mx * scale, iy * scale, mw * scale, itemH * scale,
                              isHi ? Color{.14f, .31f, .34f, .62f} : Color{.08f, .18f, .22f, .44f});
                if (isCur)
                    mesh.rect(mx * scale, iy * scale, 3.f * scale, itemH * scale, bAccent.alpha(.95f));
                mesh.disc({(mx + 16.f) * scale, (iy + itemH * .5f) * scale}, 4.f * scale, 4.f * scale,
                          bAccent, bAccent.alpha(.22f), 0, 12);
                text(std::string(biomes[size_t(bIdx)].name), mx + 28.f, iy + 8.f, 13.5f,
                     (isCur || isHi) ? bright : muted);
                if (isCur)
                    mesh.disc({(mx + mw - 14.f) * scale, (iy + itemH * .5f) * scale}, 3.5f * scale,
                              3.5f * scale, mint, mint.alpha(.25f), 0, 12);
                buttons.push_back({mx * scale, iy * scale, mw * scale, itemH * scale,
                                   UiAction::SelectBiome, bIdx});
            }
        }
        if (state.paletteMenu >= 0 && state.paletteMenuInStudio) {
            int pCount = paletteCount();
            constexpr int maxStudioPalRows = 8;
            int visRows = std::min(pCount, maxStudioPalRows);
            paletteLimit = std::max(0, pCount - visRows);
            paletteOffset = clamp(paletteOffset, 0.f, float(paletteLimit));
            int firstPal = int(std::round(paletteOffset));
            float mx = rx, my = py + 138.f, mw = rw, itemH = 34.f, footH = 34.f;
            float mh = itemH * float(visRows) + footH;
            mesh.rect((mx - 1.f) * scale, (my - 1.f) * scale, (mw + 2.f) * scale, (mh + 2.f) * scale,
                      mint.alpha(.55f));
            mesh.rect(mx * scale, my * scale, mw * scale, mh * scale, Color{.012f, .034f, .048f, .98f});
            panels.push_back({mx * scale, my * scale, mw * scale, mh * scale});
            for (int r = 0; r < visRows; ++r) {
                int i = firstPal + r;
                float iy = my + float(r) * itemH;
                bool isCur = i == state.palette;
                bool isHi = state.paletteMenu == i || isHovered(mx, iy, mw, itemH);
                const auto &pal = paletteAt(i);
                if (isHi || isCur)
                    mesh.rect(mx * scale, iy * scale, mw * scale, itemH * scale,
                              isHi ? Color{.14f, .31f, .34f, .62f} : Color{.08f, .18f, .22f, .44f});
                if (isCur)
                    mesh.rect(mx * scale, iy * scale, 3.f * scale, itemH * scale, pal.accent.alpha(.95f));
                text(std::string(pal.name), mx + 16.f, iy + 8.5f, 13.5f, (isCur || isHi) ? bright : muted);
                if (!isBuiltinPalette(i)) {
                    float tagX = mx + 24.f + textWidth(std::string(pal.name), 13.5f);
                    if (tagX < mx + mw - 135.f)
                        text("CUSTOM", tagX, iy + 11.5f, 9.f, mint.alpha(.85f), 0, .9f);
                }
                for (int s = 0; s < 5; ++s) {
                    float sx = mx + mw - 84.f + float(s) * 15.f;
                    mesh.disc({sx * scale, (iy + itemH * .5f) * scale}, 4.5f * scale, 4.5f * scale,
                              pal.animals[size_t(s)].alpha(.95f), pal.animals[size_t(s)].alpha(.5f), 0, 12);
                }
                buttons.push_back({mx * scale, iy * scale, mw * scale, itemH * scale,
                                   UiAction::SelectPalette, i});
            }
            float fy = my + itemH * float(visRows);
            mesh.line({(mx + 10.f) * scale, fy * scale}, {(mx + mw - 10.f) * scale, fy * scale}, scale,
                      border);
            bool fHov = isHovered(mx, fy, mw, footH);
            if (fHov)
                mesh.rect(mx * scale, fy * scale, mw * scale, footH * scale, Color{.12f, .27f, .31f, .55f});
            const char *editLbl = "+ CUSTOMIZE PALETTES";
            float editPad = (mw - textWidth(editLbl, 11.5f, 0, .8f)) * .5f;
            text(editLbl, mx + editPad, fy + (footH - 11.5f * 1.15f) * .5f, 11.5f, fHov ? bright : mint, 0,
                 .8f);
            buttons.push_back({mx * scale, fy * scale, mw * scale, footH * scale,
                               UiAction::OpenPaletteEditor, 0});
        }
        scale = previousScale;
    }
    if (state.acoustics) {
        // Keep type and controls the same size across themes. Only the
        // number of visible rows depends on the space between the HUD strips.
        float previousScale = scale;
        auto theme = state.soundMixes.theme;
        bool synth = theme == SoundTheme::Synthesizer;
        bool sakuraTheme = theme == SoundTheme::Sakura;
        auto rows = soundRows(theme);
        int swells = std::count_if(rows.begin(), rows.end(), [](const auto &sc) { return sc.swellColumn; });
        int total = std::max(swells, int(rows.size()) - swells);
        constexpr float pw = 1080.f, fixed = 236.f, rowHeight = 54.f;
        scale = std::min(std::max(1.f, scale), (camera.width - 20.f) / pw);
        float available = (camera.height - 264.f * previousScale) / scale;
        soundPage = std::clamp(int((available - fixed) / rowHeight), 1, total);
        soundLimit = total - soundPage;
        soundOffset = theme == listTheme ? std::min(soundOffset, float(soundLimit)) : 0.f;
        listTheme = theme;
        int first = int(std::round(soundOffset));
        float ph = fixed + rowHeight * soundPage;
        float px = (camera.width / scale - pw) * .5f;
        float py = (camera.height / scale - ph) * .5f - 12.f * previousScale / scale;
        Color panelBg{.008f, .02f, .029f, .84f}, border{.28f, .52f, .54f, .34f};
        mesh.rect(px * scale, py * scale, pw * scale, ph * scale, panelBg);
        mesh.rect(px * scale, py * scale, pw * scale, 1.5f * scale, mint.alpha(.7f));
        mesh.line({px * scale, (py + ph) * scale}, {(px + pw) * scale, (py + ph) * scale}, scale, border);
        mesh.line({px * scale, py * scale}, {px * scale, (py + ph) * scale}, scale, border);
        mesh.line({(px + pw) * scale, py * scale}, {(px + pw) * scale, (py + ph) * scale}, scale, border);
        panels.push_back({px * scale, py * scale, pw * scale, ph * scale});

        int biome = std::clamp(state.biome, 0, int(biomes.size()) - 1);
        const auto &changes = state.soundMixes.active()[biome];
        uint32_t soundMask = state.soundMixes.mask(biome);
        float splitX = px + pw * .5f;
        float colW = splitX - (px + 28) - 18;
        float rx = splitX + 18;

        // Header
        bool savedAcHover = hoverActive;
        if (state.themeMenu >= 0)
            hoverActive = false;
        constexpr float menuW = 278.f, itemH = 42.f;
        float menuX = px + 28, menuY = py + 20;
        button(menuX, menuY, menuW, soundThemes[size_t(theme)].label, UiAction::ToggleThemeMenu, true, 0,
               itemH, 16, mint, 18.f);
        V2 arrow{menuX + menuW - 23, menuY + itemH * .5f};
        float dy = state.themeMenu < 0 ? 3.f : -3.f;
        for (float dx : {-6.f, 6.f})
            mesh.line((arrow + V2{dx, -dy}) * scale, (arrow + V2{0, dy}) * scale, 2 * scale, mint);
        constexpr std::array<std::string_view, biomes.size()> scores{
            "Distant brass and strings", "Frozen glass and light",    "Molten bass and embers",
            "Choir in a vaulted space",  "Ripples of analogue light", "Reeds in a swaying tide",
            "A low string in the dark",  "Electric piano in the rain", "Glint over rolling strings",
            "Wayfarer pipes and tide pulses", "Deep bowed strings over sunken iron"};
        constexpr std::array<std::string_view, biomes.size()> sakuraScores{
            "Midnight temple koto and Otsu bamboo", "Crystal bell and soaring bamboo",
            "Deep Otsu breath and distant taiko",   "Vaulted stone echoes and In-sen koto",
            "Lively sunlit koto and Kan flute",     "Swaying bamboo grove and shishi-odoshi",
            "Solemn deep Otsu and temple bronze",   "Tea-garden koto and suikinkutsu",
            "Flowing silver koto and upper flute",  "Expansive koto and drifting breath",
            "Submerged iron temple bell and Otsu bamboo"};
        auto description = synth ? scores[biome] : sakuraTheme ? sakuraScores[biome] : biomes[biome].soundscape;
        text(std::string(description), px + 328, py + 33, 14.f, muted);
        button(px + pw - 342, py + 25, 118, "BIOME MIX", UiAction::UseBiomeMix, changes.empty(), 0, 32, 20,
               mint.alpha(.85f), 12.5f);
        bool allOn = soundMask == allSounds(theme);
        button(px + pw - 216, py + 25, 88, "ALL ON", UiAction::EnableAllSoundClasses, allOn, 0, 32, 16,
               mint.alpha(.85f), 12.5f);
        button(px + pw - 120, py + 25, 92, "CLOSE", UiAction::CloseAcoustics, false, 0, 32, 18,
               mint.alpha(.7f), 13.f);
        mesh.line({(px + 26) * scale, (py + 76) * scale}, {(px + pw - 26) * scale, (py + 76) * scale}, scale,
                  border);

        // Master audio & volume strip
        text("MASTER AUDIO", px + 28, py + 86, 13.f, muted, 0, 1.3f);
        button(px + 28, py + 105, 118, state.soundEnabled ? "SOUND ON" : "MUTED", UiAction::ToggleSound,
               state.soundEnabled, 0, 32, 16, mint.alpha(.85f), 12.5f);
        if (state.themeMenu < 0)
            text(changes.empty() ? "Following this biome's defaults" : "Custom sounds for this biome",
                 px + 158, py + 114, 14.f, muted);

        text("MASTER VOLUME", rx, py + 86, 13.f, muted, 0, 1.3f);
        text(std::to_string(int(std::round(state.soundVolume * 100))) + "%", rx + colW - 48, py + 84, 14.f,
             state.soundEnabled ? bright : faint, 2);
        slider(rx, py + 107, colW, state.soundVolume, UiAction::SetSoundVolume,
               state.soundEnabled ? mint : faint);

        mesh.line({(px + 26) * scale, (py + 152) * scale}, {(px + pw - 26) * scale, (py + 152) * scale},
                  scale, border);
        mesh.line({splitX * scale, (py + 162) * scale}, {splitX * scale, (py + ph - 40) * scale}, scale,
                  border);

        text(synth         ? "PADS, BASS & LEADS"
             : sakuraTheme ? "KOTO, SHAKUHACHI & AIR"
                           : "OCEAN BED, SWELLS & PHRASES",
             px + 28, py + 166, 13.f, mint, 0, 1.3f);
        text(synth         ? "KEYS, SEQUENCES & TANK EVENTS"
             : sakuraTheme ? "GARDEN ACCENTS & TANK EVENTS"
                           : "SNIPPETS & TANK EVENTS",
             rx, py + 166, 13.f, mint, 0, 1.3f);

        int leftRow = 0, rightRow = 0;
        for (size_t index = 0; index < rows.size(); ++index) {
            const auto &sc = rows[index];
            bool isOn = (soundMask & (1u << index)) != 0;
            float cx = sc.swellColumn ? (px + 28) : rx;
            int row = sc.swellColumn ? leftRow++ : rightRow++;
            if (row < first || row >= first + soundPage)
                continue;
            float ry = py + 192 + (row - first) * rowHeight;
            float rh = rowHeight - 4.f;
            mesh.rect(cx * scale, ry * scale, colW * scale, rh * scale,
                      isOn ? Color{.08f, .18f, .22f, .44f} : Color{.04f, .09f, .13f, .24f});
            if (isOn)
                mesh.rect(cx * scale, ry * scale, 3.f * scale, rh * scale, mint.alpha(.9f));
            Color dotCol = isOn ? mint : faint;
            mesh.disc({(cx + 16) * scale, (ry + 25) * scale}, 4.5f * scale, 4.5f * scale, dotCol,
                      dotCol.alpha(.2f), 0, 12);
            bool edited = (changes.on | changes.off) & (1u << index);
            text(std::string(sc.name) + (edited ? " *" : ""), cx + 28, ry + 5, 16.f, isOn ? bright : muted, 0,
                 .25f);
            text(std::string(sc.subtitle), cx + 28, ry + 26, 14.f, isOn ? muted : faint);

            float toggleW = 60.f, prevW = 87.f;
            float toggleX = cx + colW - toggleW - 10.f;
            float prevX = toggleX - prevW - 8.f;
            button(prevX, ry + 8.f, prevW, "PREVIEW", UiAction::PreviewSoundClass, false, int(index), 34, 11,
                   mint.alpha(.75f), 13.f);
            mesh.rect(prevX * scale, (ry + 41.f) * scale, prevW * scale, scale,
                      Color{.34f, .62f, .62f, .36f});
            button(toggleX, ry + 8.f, toggleW, isOn ? "ON" : "OFF", UiAction::ToggleSoundClass, isOn,
                   int(index), 34, 15, mint.alpha(.85f), 13.f);
        }
        if (soundLimit > 0) {
            soundTrack = {(px + pw - 25) * scale, (py + 192) * scale, 22.f * scale,
                          (rowHeight * soundPage - 4) * scale};
            thumbHeight = soundTrack.h * soundPage / total;
            float top = soundTrack.y + soundOffset * (soundTrack.h - thumbHeight) / soundLimit;
            mesh.rect(soundTrack.x + 8 * scale, soundTrack.y, 6 * scale, soundTrack.h, border);
            mesh.rect(soundTrack.x + 7 * scale, top, 8 * scale, thumbHeight, mint.alpha(.86f));
            std::string range = std::to_string(first + 1) + "-" + std::to_string(first + soundPage) + " of " +
                                std::to_string(total) + "    Wheel / PgUp / PgDn";
            text(range, px + pw - 28 - textWidth(range, 14.f), py + ph - 30, 14.f, mint);
        }
        text(changes.empty()
                 ? "PREVIEW plays any voice. Save a tank to keep custom mixes."
                 : "* Custom choice. BIOME MIX resets this theme here. Save a tank to keep all mixes.",
             px + 28, py + ph - 30, 13.f, muted);

        hoverActive = savedAcHover;
        if (state.themeMenu >= 0) {
            float y = menuY + itemH;
            float height = itemH * soundThemes.size();
            mesh.rect((menuX - 1) * scale, y * scale, (menuW + 2) * scale, (height + 1) * scale,
                      mint.alpha(.6f));
            mesh.rect(menuX * scale, y * scale, menuW * scale, height * scale, {.018f, .061f, .082f, 1.f});
            for (const auto &item : soundThemes) {
                button(menuX, y, menuW, item.label, UiAction::SetSoundTheme, state.themeMenu == int(item.id),
                       int(item.id), itemH, 16, mint, 17.f);
                if (item.id == theme)
                    mesh.disc({arrow.x * scale, (y + itemH * .5f) * scale}, 4 * scale, 4 * scale, mint, mint,
                              0, 16);
                y += itemH;
            }
        }
        scale = previousScale;
    }
    if (state.graphics) {
        // Fit every graphics control on screen even with a large interface scale.
        float previousScale = scale;
        scale = std::min(scale, camera.height / 900.f);
        float graphicsW = camera.width / scale;
        float graphicsBottom = (camera.height - 122.f * previousScale) / scale;
        float pw = std::min(760.f, graphicsW - 64.f), ph = 620.f;
        float px = graphicsW * .5f - pw * .5f;
        float py =
            clamp((graphicsBottom - 14 - ph) * .5f + 56, 64.f, std::max(64.f, graphicsBottom - ph - 14));
        Color panelBg{.008f, .02f, .029f, .72f}, border{.28f, .52f, .54f, .34f};
        mesh.rect(px * scale, py * scale, pw * scale, ph * scale, panelBg);
        mesh.rect(px * scale, py * scale, pw * scale, 1.5f * scale, mint.alpha(.7f));
        mesh.line({px * scale, (py + ph) * scale}, {(px + pw) * scale, (py + ph) * scale}, scale, border);
        mesh.line({px * scale, py * scale}, {px * scale, (py + ph) * scale}, scale, border);
        mesh.line({(px + pw) * scale, py * scale}, {(px + pw) * scale, (py + ph) * scale}, scale, border);
        panels.push_back({px * scale, py * scale, pw * scale, ph * scale});

        auto resolved = resolveGraphics(state.gfx, state.recommendedQuality);
        static constexpr std::array<const char *, 3> qLabels = {"LOW", "MEDIUM", "HIGH"};
        auto centeredBtn = [&](float x, float y, float bw, float bh, const char *label, UiAction act,
                               bool active = false, int index = 0, float fontSize = 11.5f) {
            float padX = std::max(6.f, (bw - textWidth(label, fontSize, 0, .35f)) * .5f);
            button(x, y, bw, label, act, active, index, bh, padX, mint.alpha(.85f), fontSize);
        };

        text("SETTINGS", px + 28, py + 15, 11.5f, mint, 0, 2.0f);
        text(state.graphicsTab == 0 ? "Display & performance" : "Interface & overlay", px + 26, py + 32, 28,
             bright, 1);
        centeredBtn(px + pw - 120, py + 25, 92, 32, "CLOSE", UiAction::CloseGraphics, false, 0, 13.f);
        mesh.line({(px + 26) * scale, (py + 76) * scale}, {(px + pw - 26) * scale, (py + 76) * scale}, scale,
                  border);

        // Tab strip: Performance vs Interface
        constexpr float tabW = 148.f;
        centeredBtn(px + 28.f, py + 86.f, tabW, 30.f, "PERFORMANCE", UiAction::SettingsTabPerformance,
                    state.graphicsTab == 0, 0, 11.5f);
        centeredBtn(px + 28.f + tabW + 8.f, py + 86.f, tabW, 30.f, "INTERFACE", UiAction::SettingsTabInterface,
                    state.graphicsTab == 1, 0, 11.5f);
        mesh.line({(px + 26) * scale, (py + 126) * scale}, {(px + pw - 26) * scale, (py + 126) * scale},
                  scale, border);

        float lx = px + 28.f;
        float bx = px + 216.f;
        float bw = (pw - 244.f - 24.f) / 4.f;

        if (state.graphicsTab == 0) {
            // Detected GPU, resolution, font atlas tier, and live frame timing strip.
            std::ostringstream hw;
            hw << (state.device.empty() ? "Vulkan GPU" : state.device);
            if (!state.deviceType.empty())
                hw << "  /  " << state.deviceType;
            text(hw.str(), px + 28, py + 136, 12.f, bright);
            std::ostringstream met;
            met << camera.width << "x" << camera.height << " (" << (state.hiDpiAtlas ? "2x HiDPI" : "1x")
                << " font atlas)   /   " << int(std::round(state.fps)) << " FPS";
            if (state.gpuMs > 0.01)
                met << "   (" << std::fixed << std::setprecision(1) << state.gpuMs << " ms GPU)";
            text(met.str(), px + 28, py + 155, 11.5f, muted, 2);
            mesh.line({(px + 26) * scale, (py + 180) * scale}, {(px + pw - 26) * scale, (py + 180) * scale},
                      scale, border);

            // Row 1: Quality preset
            float r1 = py + 194.f;
            text("QUALITY PRESET", lx, r1 + 8, 11.5f, muted, 0, 1.3f);
            std::string autoQ =
                std::string("AUTO (") + qLabels[size_t(std::clamp(state.recommendedQuality, 0, 2))] + ")";
            centeredBtn(bx, r1, bw + 14.f, 32, autoQ.c_str(), UiAction::SetQuality, state.gfx.quality < 0, -1,
                        11.f);
            float qx = bx + bw + 22.f;
            float qbw = (pw - (qx - px) - 28.f - 16.f) / 3.f;
            for (int q = 0; q < 3; q++)
                centeredBtn(qx + q * (qbw + 8.f), r1, qbw, 32, qLabels[size_t(q)], UiAction::SetQuality,
                            state.gfx.quality == q, q, 11.5f);
            const char *qDesc =
                resolved.quality == 2
                    ? "Full 3D massif (42 steps), detailed surfaces, up to 16 creature lights."
                : resolved.quality == 1 ? "Balanced: 30-step 3D rock, up to 10 creature lights."
                                        : "Fast: lightweight water & rock noise, 22-step rock, up to 6 lights.";
            text(qDesc, bx, r1 + 38, 11.f, faint);

            // Row 2: Internal HDR render scale
            float r2 = py + 258.f;
            text("RENDER SCALE", lx, r2 + 8, 11.5f, muted, 0, 1.3f);
            std::string autoScale = "AUTO (" + std::to_string(resolved.renderScalePct) + "%)";
            centeredBtn(bx, r2, bw + 14.f, 32, autoScale.c_str(), UiAction::SetRenderScale,
                        state.gfx.renderScalePct == 0, 0, 11.f);
            constexpr std::array<int, 4> scaleOpts = {50, 65, 80, 100};
            float sbw = (pw - (qx - px) - 28.f - 24.f) / 4.f;
            for (int i = 0; i < 4; i++) {
                std::string lbl = std::to_string(scaleOpts[size_t(i)]) + "%";
                centeredBtn(qx + i * (sbw + 8.f), r2, sbw, 32, lbl.c_str(), UiAction::SetRenderScale,
                            state.gfx.renderScalePct == scaleOpts[size_t(i)], scaleOpts[size_t(i)], 11.5f);
            }
            text("Scales HDR world resolution while keeping UI crisp at 100% native pixels.", bx, r2 + 38,
                 11.f, faint);

            // Row 3: Smoke and lighting, independent of geometry and render scale.
            float r3 = py + 322.f;
            text("SMOKE & LIGHTING", lx, r3 + 8, 11.5f, muted, 0, 1.0f);
            std::string autoSmoke = std::string("AUTO (") + (resolved.quality < 2 ? "LOW" : "HIGH") + ")";
            centeredBtn(bx, r3, bw, 32, autoSmoke.c_str(), UiAction::SetSmokeLighting,
                        state.gfx.smokeLighting < 0, -1, 11.f);
            centeredBtn(bx + bw + 8.f, r3, bw, 32, "LOW", UiAction::SetSmokeLighting,
                        state.gfx.smokeLighting == 0, 0, 11.5f);
            centeredBtn(bx + 2 * (bw + 8.f), r3, bw, 32, "HIGH", UiAction::SetSmokeLighting,
                        state.gfx.smokeLighting == 1, 1, 11.5f);
            text(resolved.lowSmokeLighting
                     ? "Sulphur Spires: softer smoke and creature lights without self-shadows."
                     : "Sulphur Spires: procedural smoke; lighting follows quality preset.",
                 bx, r3 + 38, 11.f, faint);

            // Row 4: 3D Hardware MSAA
            float r4 = py + 386.f;
            text("3D MSAA", lx, r4 + 8, 11.5f, muted, 0, 1.3f);
            std::string autoMsaa = std::string("AUTO (") + (resolved.quality >= 2 ? "4X" : "OFF") + ")";
            centeredBtn(bx, r4, bw, 32, autoMsaa.c_str(), UiAction::SetMsaa, state.gfx.msaa < 0, -1, 11.f);
            centeredBtn(bx + bw + 8.f, r4, bw, 32, "OFF", UiAction::SetMsaa, state.gfx.msaa == 1, 1, 11.5f);
            centeredBtn(bx + 2 * (bw + 8.f), r4, bw, 32, "2X", UiAction::SetMsaa, state.gfx.msaa == 2, 2,
                        11.5f);
            centeredBtn(bx + 3 * (bw + 8.f), r4, bw, 32, "4X", UiAction::SetMsaa, state.gfx.msaa == 4, 4,
                        11.5f);
            text("Hardware edge smoothing for Open Voyage & Shipwreck (4x on High by default).", bx, r4 + 38,
                 11.f, faint);

            // Row 5: HDR Bloom
            float r5 = py + 450.f;
            text("HDR BLOOM", lx, r5 + 8, 11.5f, muted, 0, 1.3f);
            centeredBtn(bx, r5, bw, 32, "OFF", UiAction::SetBloomMode, !state.gfx.bloom, 0, 11.5f);
            centeredBtn(bx + bw + 8.f, r5, bw, 32, "ON", UiAction::SetBloomMode, state.gfx.bloom, 1, 11.5f);

            // Row 6: Frame rate limit
            float r6 = py + 502.f;
            text("FRAME LIMIT", lx, r6 + 8, 11.5f, muted, 0, 1.3f);
            constexpr std::array<int, 4> fpsOpts = {0, 30, 60, 120};
            constexpr std::array<const char *, 4> fpsLbls = {"AUTO", "30 FPS", "60 FPS", "120 FPS"};
            for (int i = 0; i < 4; i++)
                centeredBtn(bx + i * (bw + 8.f), r6, bw, 32, fpsLbls[size_t(i)], UiAction::SetFpsLimit,
                            state.gfx.fpsLimit == fpsOpts[size_t(i)], fpsOpts[size_t(i)], 11.5f);

            text("Saved locally to graphics.cfg (machine-specific; does not alter shared tanks).", px + 28,
                 py + ph - 28, 11.f, faint);
        } else {
            // Row 1: Interface Scale
            float r1 = py + 148.f;
            text("INTERFACE SCALE", lx, r1 + 8, 11.5f, muted, 0, 1.3f);
            constexpr std::array<int, 4> uiOpts = {90, 100, 115, 130};
            int curUiPct = int(std::lround(state.gfx.uiScale * 100.f));
            for (int i = 0; i < 4; i++) {
                std::string lbl = std::to_string(uiOpts[size_t(i)]) + "%";
                centeredBtn(bx + i * (bw + 8.f), r1, bw, 32, lbl.c_str(), UiAction::SetUiScale,
                            std::abs(curUiPct - uiOpts[size_t(i)]) <= 2, uiOpts[size_t(i)], 11.5f);
            }
            text("Adjusts HUD text and control size without changing world rendering.", bx, r1 + 38, 11.f,
                 faint);

            // Row 2: Clock mode (same switch as clicking the clock readout)
            float r2 = py + 224.f;
            float modeW = 160.f;
            text("CLOCK MODE", lx, r2 + 8, 11.5f, muted, 0, 1.3f);
            centeredBtn(bx, r2, modeW, 32, "SIMULATION", UiAction::SetClockMode, !state.systemClock, 0, 11.5f);
            centeredBtn(bx + modeW + 8.f, r2, modeW, 32, "LOCAL TIME", UiAction::SetClockMode,
                        state.systemClock, 1, 11.5f);
            text("Switch between elapsed habitat timer and local system clock (or click the clock).", bx,
                 r2 + 38, 11.f, faint);

            // Row 3: Keep clock shown when interface is hidden
            float r3 = py + 300.f;
            text("CLOCK WHEN HIDDEN", lx, r3 + 8, 11.5f, muted, 0, 1.0f);
            centeredBtn(bx, r3, bw, 32, "OFF", UiAction::SetKeepClockHidden, !state.keepClockHidden, 0, 11.5f);
            centeredBtn(bx + bw + 8.f, r3, bw, 32, "ON", UiAction::SetKeepClockHidden, state.keepClockHidden,
                        1, 11.5f);
            text("Keep the top-right clock visible when the HUD is hidden (Tab / screensaver).", bx, r3 + 38,
                 11.f, faint);

            // Row 4: Keep top-left title shown when interface is hidden
            float r4 = py + 376.f;
            text("TITLE WHEN HIDDEN", lx, r4 + 8, 11.5f, muted, 0, 1.0f);
            centeredBtn(bx, r4, bw, 32, "OFF", UiAction::SetKeepTitleHidden, !state.keepTitleHidden, 0, 11.5f);
            centeredBtn(bx + bw + 8.f, r4, bw, 32, "ON", UiAction::SetKeepTitleHidden, state.keepTitleHidden,
                        1, 11.5f);
            text("Keep the top-left habitat title visible when the HUD is hidden (Tab / screensaver).", bx,
                 r4 + 38, 11.f, faint);

            text("Interface scale saves to graphics.cfg; clock and hidden-HUD options save to session.cfg.",
                 px + 28, py + ph - 28, 11.f, faint);
        }
        scale = previousScale;
    }
    if (state.cyclePanel) {
        constexpr int rows = (int(biomes.size()) + 1) / 2;
        constexpr float rowH = 44.f, rowStride = 48.f;
        constexpr float pw = 920.f;
        constexpr float cardsTop = 282.f;
        constexpr float footerY = cardsTop + float(rows) * rowStride + 10.f;
        constexpr float ph = footerY + 28.f;
        float previousScale = scale;
        float top = 114.f * previousScale;
        float bottom = (by - 14.f) * previousScale;
        scale = std::min({previousScale, (camera.width - 20.f) / pw, (bottom - top) / ph});
        float px = (camera.width / scale - pw) * .5f;
        float py = ((top + bottom) / scale - ph) * .5f;
        Color panelBg{.008f, .02f, .029f, .84f}, border{.28f, .52f, .54f, .34f};
        mesh.rect(px * scale, py * scale, pw * scale, ph * scale, panelBg);
        mesh.rect(px * scale, py * scale, pw * scale, 1.5f * scale, mint.alpha(.7f));
        mesh.line({px * scale, (py + ph) * scale}, {(px + pw) * scale, (py + ph) * scale}, scale, border);
        mesh.line({px * scale, py * scale}, {px * scale, (py + ph) * scale}, scale, border);
        mesh.line({(px + pw) * scale, py * scale}, {(px + pw) * scale, (py + ph) * scale}, scale, border);
        panels.push_back({px * scale, py * scale, pw * scale, ph * scale});

        auto centeredBtn = [&](float x, float y, float bw, float bh, const char *label, UiAction act,
                               bool active = false, int index = 0, float fontSize = 12.f) {
            float padX = std::max(6.f, (bw - textWidth(label, fontSize, 0, .35f)) * .5f);
            button(x, y, bw, label, act, active, index, bh, padX, mint.alpha(.85f), fontSize);
        };

        // Header
        text("BIOME CYCLE", px + 28, py + 15, 11.5f, mint, 0, 2.0f);
        text("Automatic habitat rotation & order", px + 26, py + 32, 28, bright, 1);
        centeredBtn(px + pw - 120, py + 25, 92, 32, "CLOSE", UiAction::CloseCycle, false, 0, 13.f);
        mesh.line({(px + 26) * scale, (py + 76) * scale}, {(px + pw - 26) * scale, (py + 76) * scale}, scale,
                  border);

        // Section 1: Enable/Disable switch & live status
        int enabledCount = state.cycle.enabledCount();
        text("AUTO-CYCLE", px + 28, py + 86, 11.5f, muted, 0, 1.3f);
        centeredBtn(px + 28, py + 106, 128, 34, state.cycle.enabled ? "CYCLE ON" : "CYCLE OFF",
                    UiAction::ToggleCycle, state.cycle.enabled, 0, 12.5f);
        if (!state.cycle.enabled) {
            text("Off  -  habitats stay until you switch them.", px + 172, py + 116, 13.f, muted);
        } else if (enabledCount == 0) {
            text("Enable at least one biome below to start cycling.", px + 172, py + 116, 13.f,
                 Color{1, .67f, .35f, 1});
        } else if (nextCycleBiome == state.biome) {
            text("Only the current biome is enabled.", px + 172, py + 116, 13.f, muted);
        } else {
            std::string status = "Next: " + std::string(biomes[size_t(nextCycleBiome)].name) + " in " +
                                 formatCountdown(int(std::ceil(state.cycleRemaining)));
            if (state.paused)
                status += "  (paused)";
            text(status, px + 172, py + 116, 13.f, bright);
        }
        if (nextCycleBiome >= 0 && nextCycleBiome != state.biome)
            centeredBtn(px + pw - 134, py + 106, 106, 34, "NEXT NOW", UiAction::CycleNow, false, 0, 11.5f);
        mesh.line({(px + 26) * scale, (py + 152) * scale}, {(px + pw - 26) * scale, (py + 152) * scale},
                  scale, border);

        // Section 2: Timer interval presets & fine step controls
        text("CYCLE INTERVAL", px + 28, py + 164, 11.5f, muted, 0, 1.3f);
        centeredBtn(px + pw - 188, py + 158, 30, 26, "-", UiAction::CycleIntervalStep, false, -1, 13.f);
        std::string durStr = formatCycleDuration(state.cycle.intervalSeconds);
        float durX = px + pw - 158.f + (100.f - textWidth(durStr, 13.5f, 2)) * .5f;
        text(durStr, durX, py + 163, 13.5f, bright, 2);
        centeredBtn(px + pw - 58, py + 158, 30, 26, "+", UiAction::CycleIntervalStep, false, 1, 13.f);

        constexpr std::array<int, 6> presets = {30, 60, 300, 900, 1800, 3600};
        constexpr std::array<const char *, 6> presetLabels = {"30 SEC", "1 MIN",  "5 MIN",
                                                              "15 MIN", "30 MIN", "1 HOUR"};
        float presetGap = 8.f;
        float presetW = (pw - 56.f - presetGap * float(presets.size() - 1)) / float(presets.size());
        for (size_t i = 0; i < presets.size(); ++i)
            centeredBtn(px + 28.f + float(i) * (presetW + presetGap), py + 193.f, presetW, 32.f,
                        presetLabels[i], UiAction::SetCycleInterval,
                        state.cycle.intervalSeconds == presets[i], presets[i], 11.5f);
        mesh.line({(px + 26) * scale, (py + 238) * scale}, {(px + pw - 26) * scale, (py + 238) * scale},
                  scale, border);

        // Section 3: Enabled biomes & drag-to-reorder sequence in two columns
        std::string countHdr = "BIOMES & ORDER  (" + std::to_string(enabledCount) + " / " +
                               std::to_string(biomes.size()) + ")";
        text(countHdr, px + 28, py + 252, 11.5f, mint, 0, 1.3f);
        centeredBtn(px + pw - 294, py + 245, 118, 26, "RESET ORDER", UiAction::ResetCycleOrder,
                    state.cycle.hasCustomOrder(), 0, 10.8f);
        centeredBtn(px + pw - 168, py + 245, 64, 26, "ALL", UiAction::CycleAllBiomes,
                    enabledCount == int(biomes.size()), 0, 11.f);
        centeredBtn(px + pw - 96, py + 245, 68, 26, "NONE", UiAction::CycleNoBiomes, enabledCount == 0, 0,
                    11.f);

        float colGap = 20.f;
        float colW = (pw - 56.f - colGap) * .5f;
        bool dragging = state.cycleDragSlot >= 0 && state.cycleDragSlot < int(biomes.size());
        int dropSlot = dragging ? std::clamp(state.cycleDropSlot, 0, int(biomes.size()) - 1) : -1;
        BiomeCycleConfig previewCycle = state.cycle;
        if (dragging)
            previewCycle.moveOrder(state.cycleDragSlot, dropSlot);

        auto formatSlotNum = [](int slot) {
            std::ostringstream ss;
            ss << std::setfill('0') << std::setw(2) << (slot + 1);
            return ss.str();
        };
        auto drawBiomeCard = [&](float cx, float ry, int slot, int bIdx, bool floating, bool hovered) {
            bool isOn = state.cycle.hasBiome(bIdx);
            bool isCur = (bIdx == state.biome);
            Color bAccent = paletteAt(biomes[size_t(bIdx)].defaultPalette).accent;
            Color cardBg = floating  ? Color{.07f, .19f, .24f, .96f}
                           : isOn    ? (hovered ? Color{.12f, .25f, .30f, .58f} : Color{.08f, .18f, .22f, .44f})
                           : hovered ? Color{.08f, .16f, .21f, .40f}
                                     : Color{.04f, .09f, .13f, .24f};
            mesh.rect(cx * scale, ry * scale, colW * scale, rowH * scale, cardBg);
            if (floating) {
                Color glow = mint.alpha(.9f);
                mesh.rect(cx * scale, ry * scale, colW * scale, 1.5f * scale, glow);
                mesh.rect(cx * scale, (ry + rowH - 1.5f) * scale, colW * scale, 1.5f * scale, glow);
                mesh.rect(cx * scale, ry * scale, 3.f * scale, rowH * scale, bAccent.alpha(.98f));
                mesh.rect((cx + colW - 1.5f) * scale, ry * scale, 1.5f * scale, rowH * scale, glow);
            } else if (isOn) {
                mesh.rect(cx * scale, ry * scale, 3.f * scale, rowH * scale, bAccent.alpha(.9f));
            }
            // Subtle 2x3 drag grip dots on the left
            Color gripCol = (floating || hovered) ? muted : faint.alpha(.65f);
            for (int gr = 0; gr < 3; ++gr)
                for (int gc = 0; gc < 2; ++gc)
                    mesh.disc({(cx + 10.5f + float(gc) * 4.5f) * scale,
                               (ry + 15.f + float(gr) * 7.f) * scale},
                              1.25f * scale, 1.25f * scale, gripCol, gripCol, 0, 8);
            text(formatSlotNum(slot), cx + 23.f, ry + 15.f, 10.5f, (floating || hovered) ? muted : faint, 2);
            Color dotCol = isOn ? bAccent : faint;
            mesh.disc({(cx + 49.f) * scale, (ry + rowH * .5f) * scale}, 4.2f * scale, 4.2f * scale, dotCol,
                      dotCol.alpha(.22f), 0, 12);
            std::string bName = std::string(biomes[size_t(bIdx)].name);
            text(bName, cx + 60.f, ry + 5.f, 14.f, (isOn || floating || hovered) ? bright : muted, 0, .2f);
            if (isCur) {
                float tagX = cx + 68.f + textWidth(bName, 14.f, 0, .2f);
                text("CURRENT", tagX, ry + 8.5f, 9.2f, mint, 0, 1.0f);
            }
            text(std::string(biomes[size_t(bIdx)].soundscape), cx + 60.f, ry + 24.f, 11.f,
                 isOn ? muted : faint);

            // Visual ON/OFF pill on the right
            float pillW = 50.f, pillH = 26.f;
            float pillX = cx + colW - pillW - 8.f, pillY = ry + (rowH - pillH) * .5f;
            mesh.rect(pillX * scale, pillY * scale, pillW * scale, pillH * scale,
                      isOn ? Color{.14f, .31f, .33f, .50f} : Color{.06f, .13f, .17f, .30f});
            if (isOn)
                mesh.rect(pillX * scale, (pillY + pillH - 1.f) * scale, pillW * scale, scale,
                          bAccent.alpha(.85f));
            const char *pillLbl = isOn ? "ON" : "OFF";
            float pillPad = (pillW - textWidth(pillLbl, 11.f, 0, .35f)) * .5f;
            text(pillLbl, pillX + pillPad, pillY + (pillH - 11.f * 1.15f) * .5f, 11.f,
                 isOn ? Color{.82f, .96f, .9f, 1} : Color{.5f, .68f, .71f, .94f}, 0, .35f);
        };

        cycleCards.resize(biomes.size());
        for (int slot = 0; slot < int(biomes.size()); ++slot) {
            int col = slot / rows, row = slot % rows;
            float cx = px + 28.f + float(col) * (colW + colGap);
            float ry = py + cardsTop + float(row) * rowStride;
            cycleCards[size_t(slot)] = {cx * scale, ry * scale, colW * scale, rowH * scale};
            if (dragging && slot == dropSlot) {
                // Drop target slot placeholder
                mesh.rect(cx * scale, ry * scale, colW * scale, rowH * scale, Color{.06f, .18f, .22f, .32f});
                mesh.rect(cx * scale, ry * scale, colW * scale, 1.5f * scale, mint.alpha(.75f));
                mesh.rect(cx * scale, (ry + rowH - 1.5f) * scale, colW * scale, 1.5f * scale, mint.alpha(.75f));
                mesh.rect(cx * scale, ry * scale, 1.5f * scale, rowH * scale, mint.alpha(.75f));
                mesh.rect((cx + colW - 1.5f) * scale, ry * scale, 1.5f * scale, rowH * scale, mint.alpha(.75f));
                text(formatSlotNum(slot), cx + 23.f, ry + 15.f, 10.5f, mint.alpha(.85f), 2);
                text("DROP HERE", cx + 60.f, ry + 15.f, 11.f, mint.alpha(.85f), 0, 1.2f);
            } else {
                int bIdx = previewCycle.order[size_t(slot)];
                bool hovered = !dragging && isHovered(cx, ry, colW, rowH);
                drawBiomeCard(cx, ry, slot, bIdx, false, hovered);
                buttons.push_back(
                    {cx * scale, ry * scale, colW * scale, rowH * scale, UiAction::ToggleCycleBiome, bIdx});
            }
        }
        if (dragging) {
            int dragBiome = state.cycle.order[size_t(state.cycleDragSlot)];
            float fx = clamp(state.pointerX / scale - colW * .5f, px + 20.f, px + pw - colW - 20.f);
            float fy = clamp(state.pointerY / scale - rowH * .5f, py + cardsTop - 12.f,
                             py + footerY - rowH);
            drawBiomeCard(fx, fy, dropSlot, dragBiome, true, true);
        }

        text("Drag cards to reorder (applies to Cycle and B). Click a card to toggle. Saved to session.cfg.",
             px + 28, py + footerY, 11.f, faint);
        scale = previousScale;
    }
    if (state.help) {
        constexpr float pw = 620.f, ph = 526.f;
        float previousScale = scale;
        float top = 114.f * previousScale;
        float bottom = (by - 14.f) * previousScale;
        scale = std::min({previousScale, (camera.width - 20.f) / pw, (bottom - top) / ph});
        float px = (camera.width / scale - pw) * .5f;
        float py = ((top + bottom) / scale - ph) * .5f;
        Color panelBg{.008f, .02f, .029f, .88f}, border{.28f, .52f, .54f, .34f};
        mesh.rect(px * scale, py * scale, pw * scale, ph * scale, panelBg);
        mesh.rect(px * scale, py * scale, pw * scale, 1.5f * scale, mint.alpha(.7f));
        mesh.line({px * scale, (py + ph) * scale}, {(px + pw) * scale, (py + ph) * scale}, scale, border);
        mesh.line({px * scale, py * scale}, {px * scale, (py + ph) * scale}, scale, border);
        mesh.line({(px + pw) * scale, py * scale}, {(px + pw) * scale, (py + ph) * scale}, scale, border);
        panels.push_back({px * scale, py * scale, pw * scale, ph * scale});

        text("GUIDE", px + 28, py + 15, 11.5f, mint, 0, 2.0f);
        text("A small guide to the deep", px + 26, py + 32, 28, bright, 1);
        float closePad = (92.f - textWidth("CLOSE", 13.f, 0, .35f)) * .5f;
        button(px + pw - 120, py + 25, 92, "CLOSE", UiAction::CloseHelp, false, 0, 32, closePad,
               mint.alpha(.7f), 13.f);
        mesh.line({(px + 26) * scale, (py + 76) * scale}, {(px + pw - 26) * scale, (py + 76) * scale}, scale,
                  border);
        const std::array<const char *, 16> lines = {
            travelling ? "Left click to move to the next shot."
            : state.biome == silverTide ? "Scroll into the shoal to see individual sardines."
                                        : "Left click a creature to observe it.",
            wreckMode ? "Right click to switch between cinematic and wreck views."
            : travelling ? "Right click to switch between cinematic and chase."
                         : "Left click open water to release nutrients.",
            travelling ? "AVG SHOT sets the pace. Turn Cinematic off to hold a shot."
                       : "Right-click the glass to scatter nearby fish.",
            "Scroll to zoom. Middle drag to explore.",
            travelling ? "Middle drag to orbit. Release to return."
                       : "1 / 2 / 3   Habitat, density, regulation views.",
            "B / Shift+B   Next / previous biome. Click BIOME for quick list.",
            "P / Shift+P   Next / previous palette. Click palette for list.",
            "K   Open Ecosystem studio (species, schooling, palettes, tanks).",
            "A   Acoustics (choose a theme, scroll and preview sounds).",
            "M   Mute / unmute soundscape.",
            "T   Biome cycle timer & drag-to-reorder habitats.",
            "Click the gear button for Performance & Interface settings (L  bloom).",
            travelling ? "C   Toggle cinematic camera." : "C   Toggle flow currents overlay.",
            "Space   Pause.    - / +   Change simulation speed.",
            "R   Reseed the habitat.    Escape   Close overlay / quit.",
            "Tab   Hide the instruments.    F11   Fullscreen.    H   Close guide."};
        for (size_t i = 0; i < lines.size(); i++)
            text(lines[i], px + 28, py + 92 + float(i) * 26.f, 13, muted);
        scale = previousScale;
    }
    if (biomePopOpen) {
        float previousScale = scale;
        constexpr float mw = 340.f, headerH = 28.f, baseItemH = 33.f;
        float availH = std::max(140.f, by - 28.f);
        float itemH = std::min(baseItemH, (availH - headerH) / float(biomes.size()));
        float mh = headerH + itemH * float(biomes.size());
        float mx = clamp(biomeBtnX, 30.f, std::max(30.f, w - 30.f - mw));
        float my = by - 12.f - mh;
        Color border{.28f, .52f, .54f, .46f};
        mesh.rect((mx - 1.f) * scale, (my - 1.f) * scale, (mw + 2.f) * scale, (mh + 2.f) * scale, border);
        mesh.rect(mx * scale, my * scale, mw * scale, mh * scale, Color{.009f, .025f, .036f, .96f});
        mesh.rect(mx * scale, my * scale, mw * scale, 1.5f * scale, mint.alpha(.78f));
        panels.push_back({mx * scale, my * scale, mw * scale, mh * scale});
        text("SELECT BIOME", mx + 14.f, my + 8.f, 10.f, mint, 0, 1.4f);
        std::string keyHint = "B / SHIFT+B";
        text(keyHint, mx + mw - 14.f - textWidth(keyHint, 9.5f, 0, .8f), my + 8.5f, 9.5f, faint, 0, .8f);
        mesh.line({(mx + 10.f) * scale, (my + headerH) * scale},
                  {(mx + mw - 10.f) * scale, (my + headerH) * scale}, scale, border);
        for (int slot = 0; slot < int(biomes.size()); ++slot) {
            int bIdx = state.cycle.order[size_t(slot)];
            float iy = my + headerH + float(slot) * itemH;
            bool isCur = bIdx == state.biome;
            bool isHi = state.biomeMenu == slot || isHovered(mx, iy, mw, itemH);
            Color bAccent = paletteAt(biomes[size_t(bIdx)].defaultPalette).accent;
            if (isHi || isCur)
                mesh.rect(mx * scale, iy * scale, mw * scale, itemH * scale,
                          isHi ? Color{.14f, .31f, .34f, .62f} : Color{.08f, .18f, .22f, .42f});
            if (isCur)
                mesh.rect(mx * scale, iy * scale, 3.f * scale, itemH * scale, bAccent.alpha(.95f));
            std::ostringstream ns;
            ns << std::setfill('0') << std::setw(2) << (slot + 1);
            float textY = iy + (itemH - 13.f * 1.15f) * .5f;
            text(ns.str(), mx + 12.f, iy + (itemH - 10.f * 1.15f) * .5f, 10.f, faint, 2);
            mesh.disc({(mx + 38.f) * scale, (iy + itemH * .5f) * scale}, 4.f * scale, 4.f * scale, bAccent,
                      bAccent.alpha(.22f), 0, 12);
            text(std::string(biomes[size_t(bIdx)].name), mx + 50.f, textY, 13.f,
                 (isCur || isHi) ? bright : muted);
            if (isCur) {
                float tagW = textWidth("ACTIVE", 9.f, 0, 1.f);
                text("ACTIVE", mx + mw - 14.f - tagW, iy + (itemH - 9.f * 1.15f) * .5f, 9.f, mint, 0, 1.f);
            }
            buttons.push_back({mx * scale, iy * scale, mw * scale, itemH * scale,
                               UiAction::SelectBiome, bIdx});
        }
        scale = previousScale;
    }
    if (state.paletteEditor) {
        constexpr float pw = 448.f, ph = 616.f;
        float previousScale = scale;
        float top = 104.f * previousScale;
        float bottom = (by - 14.f) * previousScale;
        scale = std::min({previousScale, (camera.width - 32.f) / pw, (bottom - top) / ph});
        float px = camera.width / scale - pw - 28.f;
        float py = ((top + bottom) / scale - ph) * .5f;
        Color panelBg{.008f, .02f, .029f, .86f}, border{.28f, .52f, .54f, .36f};
        mesh.rect(px * scale, py * scale, pw * scale, ph * scale, panelBg);
        mesh.rect(px * scale, py * scale, pw * scale, 1.5f * scale, mint.alpha(.78f));
        mesh.line({px * scale, (py + ph) * scale}, {(px + pw) * scale, (py + ph) * scale}, scale, border);
        mesh.line({px * scale, py * scale}, {px * scale, (py + ph) * scale}, scale, border);
        mesh.line({(px + pw) * scale, py * scale}, {(px + pw) * scale, (py + ph) * scale}, scale, border);
        panels.push_back({px * scale, py * scale, pw * scale, ph * scale});

        auto centeredBtn = [&](float x, float y, float bw, float bh, const char *label, UiAction act,
                               bool active = false, int index = 0, Color accent = Color{},
                               float fontSize = 11.5f) {
            Color useAccent = accent.a > 0.f ? accent : mint.alpha(.85f);
            float padX = std::max(5.f, (bw - textWidth(label, fontSize, 0, .35f)) * .5f);
            button(x, y, bw, label, act, active, index, bh, padX, useAccent, fontSize);
        };
        auto gradientSlider = [&](float x, float y, float sw, float t, UiAction act, Color knobFill,
                                  auto colorAt) {
            t = clamp(t);
            bool hov = isHovered(x, y - 3.f, sw, 28.f);
            float trackY = y + 9.f;
            float trackH = hov ? 8.f : 6.f;
            float ty = trackY + (6.f - trackH) * .5f;
            constexpr int segs = 24;
            float segW = sw / float(segs);
            for (int s = 0; s < segs; ++s) {
                Color c = colorAt((float(s) + .5f) / float(segs));
                mesh.rect((x + float(s) * segW) * scale, ty * scale, (segW + .6f) * scale, trackH * scale,
                          c.alpha(.94f));
            }
            mesh.line({x * scale, ty * scale}, {(x + sw) * scale, ty * scale}, scale, border);
            mesh.line({x * scale, (ty + trackH) * scale}, {(x + sw) * scale, (ty + trackH) * scale}, scale,
                      border);
            float knobX = x + sw * t;
            if (hov)
                mesh.disc({knobX * scale, (trackY + 3.f) * scale}, 11.5f * scale, 11.5f * scale,
                          knobFill.alpha(.30f), knobFill.alpha(0.f), 0, 16);
            mesh.disc({knobX * scale, (trackY + 3.f) * scale}, (hov ? 9.f : 8.f) * scale,
                      (hov ? 9.f : 8.f) * scale, Color{.92f, .98f, .96f, 1.f}, knobFill.alpha(.55f), 0, 16);
            mesh.disc({knobX * scale, (trackY + 3.f) * scale}, 4.5f * scale, 4.5f * scale,
                      knobFill.alpha(1.f), knobFill.alpha(.85f), 0, 14);
            sliders.push_back({x * scale, (y - 3.f) * scale, sw * scale, 28.f * scale, act, 0});
        };

        float ix = px + 24.f, iw = pw - 48.f;
        // 1. Header
        text("PALETTE STUDIO", ix, py + 14.f, 10.5f, mint, 0, 2.0f);
        text("Custom colour scheme", ix - 1.f, py + 29.f, 24.f, bright, 1);
        centeredBtn(px + pw - 96.f, py + 22.f, 72.f, 28.f, "CLOSE", UiAction::ClosePaletteEditor, false, 0,
                    mint.alpha(.7f), 11.5f);
        mesh.line({(px + 22.f) * scale, (py + 66.f) * scale}, {(px + pw - 22.f) * scale, (py + 66.f) * scale},
                  scale, border);

        // 2. Active palette selector
        bool isSavedCustom = !state.paletteDraftIsNew && !isBuiltinPalette(state.palette) &&
                             !state.paletteDraft.id.empty();
        std::string badge = state.paletteDraftIsNew ? "NEW DRAFT"
                            : state.paletteDirty    ? "UNSAVED *"
                            : isSavedCustom         ? "CUSTOM"
                                                    : "BUILT-IN";
        text("ACTIVE PALETTE", ix, py + 76.f, 10.5f, muted, 0, 1.3f);
        text(badge, ix + iw - textWidth(badge, 10.f, 0, 1.1f), py + 76.f, 10.f,
             (state.paletteDirty || state.paletteDraftIsNew || isSavedCustom) ? mint : faint, 0, 1.1f);
        centeredBtn(ix, py + 94.f, 28.f, 30.f, "<", UiAction::PaletteEditorPrev, false, 0, mint.alpha(.7f),
                    12.5f);
        float midW = iw - 28.f - 28.f - 70.f - 14.f;
        float midX = ix + 32.f;
        mesh.rect(midX * scale, (py + 94.f) * scale, midW * scale, 30.f * scale, Color{.05f, .12f, .16f, .44f});
        mesh.disc({(midX + 13.f) * scale, (py + 109.f) * scale}, 4.f * scale, 4.f * scale,
                  state.paletteDraft.accent, state.paletteDraft.accent.alpha(.25f), 0, 12);
        std::string dispName = state.paletteDraft.name.empty() ? "Untitled" : state.paletteDraft.name;
        if (dispName.size() > 19)
            dispName = dispName.substr(0, 18) + "..";
        text(dispName, midX + 24.f, py + 101.f, 13.f, bright);
        std::string idxTag = std::to_string(state.palette + 1) + "/" + std::to_string(paletteCount());
        text(idxTag, midX + midW - 8.f - textWidth(idxTag, 10.5f, 2), py + 103.f, 10.5f, faint, 2);
        centeredBtn(midX + midW + 4.f, py + 94.f, 28.f, 30.f, ">", UiAction::PaletteEditorNext, false, 0,
                    mint.alpha(.7f), 12.5f);
        centeredBtn(ix + iw - 70.f, py + 94.f, 70.f, 30.f, "+ NEW", UiAction::PaletteEditorNew, false, 0,
                    mint.alpha(.85f), 11.f);

        // 3. Inline Name Input
        text("PALETTE NAME", ix, py + 134.f, 10.5f, muted, 0, 1.3f);
        const char *nameHint = state.paletteNameEditing ? "TYPE NAME  /  ENTER" : "CLICK TO RENAME";
        text(nameHint, ix + iw - textWidth(nameHint, 9.5f, 0, 1.0f), py + 135.f, 9.5f,
             state.paletteNameEditing ? mint : faint, 0, 1.0f);
        float nameY = py + 151.f, nameH = 32.f;
        bool nameHov = isHovered(ix, nameY, iw, nameH);
        mesh.rect(ix * scale, nameY * scale, iw * scale, nameH * scale,
                  state.paletteNameEditing ? Color{.09f, .22f, .27f, .64f}
                  : nameHov                ? Color{.08f, .18f, .23f, .52f}
                                           : Color{.05f, .11f, .15f, .40f});
        Color nameBorder = state.paletteNameEditing ? mint.alpha(.92f) : nameHov ? mint.alpha(.48f) : border;
        mesh.line({ix * scale, nameY * scale}, {(ix + iw) * scale, nameY * scale}, scale, nameBorder);
        mesh.line({ix * scale, (nameY + nameH) * scale}, {(ix + iw) * scale, (nameY + nameH) * scale}, scale,
                  nameBorder);
        mesh.line({ix * scale, nameY * scale}, {ix * scale, (nameY + nameH) * scale}, scale, nameBorder);
        mesh.line({(ix + iw) * scale, nameY * scale}, {(ix + iw) * scale, (nameY + nameH) * scale}, scale,
                  nameBorder);
        if (state.paletteDraft.name.empty() && state.paletteNameEditing) {
            text("Type a palette name...", ix + 12.f, nameY + 8.f, 13.f, faint);
        } else {
            text(state.paletteDraft.name, ix + 12.f, nameY + 8.f, 13.5f, bright);
        }
        if (state.paletteNameEditing && std::fmod(state.paletteCaretTime, 1.f) < .62f) {
            float caretX = ix + 13.f + textWidth(state.paletteDraft.name, 13.5f);
            mesh.rect(caretX * scale, (nameY + 7.f) * scale, 1.8f * scale, 18.f * scale, mint);
        }
        buttons.push_back({ix * scale, nameY * scale, iw * scale, nameH * scale,
                           UiAction::PaletteEditorEditName, 0});

        // 4. 12 Role Swatches
        int role = std::clamp(state.paletteEditRole, 0, paletteRoleCount - 1);
        text("CREATURES", ix, py + 194.f, 10.5f, muted, 0, 1.3f);
        for (int i = 0; i < 5; ++i) {
            float sx = ix + 34.f + float(i) * 82.f;
            float sy = py + 225.f;
            swatch(sx, sy, 14.f, state.paletteDraft.animals[size_t(i)], role == i,
                   UiAction::PaletteEditorSelectRole, i);
        }
        text("FLORA", ix, py + 255.f, 10.5f, muted, 0, 1.3f);
        for (int i = 0; i < 4; ++i) {
            float sx = ix + 20.f + float(i) * 50.f;
            float sy = py + 286.f;
            swatch(sx, sy, 12.f, state.paletteDraft.plants[size_t(i)], role == 5 + i,
                   UiAction::PaletteEditorSelectRole, 5 + i);
        }
        mesh.line({(ix + 204.f) * scale, (py + 257.f) * scale}, {(ix + 204.f) * scale, (py + 314.f) * scale},
                  scale, border);
        text("ENVIRONMENT", ix + 220.f, py + 255.f, 10.5f, muted, 0, 1.3f);
        Color waterVis{clamp(state.paletteDraft.water.r * .42f + .08f),
                       clamp(state.paletteDraft.water.g * .62f + .10f),
                       clamp(state.paletteDraft.water.b * .74f + .10f), 1.f};
        std::array<Color, 3> envCols = {waterVis, state.paletteDraft.accent, state.paletteDraft.nutrients};
        static constexpr std::array<const char *, 3> envLbls = {"WATER", "ACCENT", "FOOD"};
        for (int i = 0; i < 3; ++i) {
            float sx = ix + 236.f + float(i) * 66.f;
            float sy = py + 286.f;
            swatch(sx, sy, 12.f, envCols[size_t(i)], role == 9 + i, UiAction::PaletteEditorSelectRole, 9 + i);
            float lw = textWidth(envLbls[size_t(i)], 8.8f, 0, .6f);
            text(envLbls[size_t(i)], sx - lw * .5f, py + 305.f, 8.8f,
                 role == 9 + i ? mint : faint, 0, .6f);
        }
        mesh.line({(px + 22.f) * scale, (py + 324.f) * scale}, {(px + pw - 22.f) * scale, (py + 324.f) * scale},
                  scale, border);

        // 5. Shared HSL Colour Picker
        Hsl hsl = paletteRoleToSliders(state.paletteDraft, role);
        bool isWater = (role == 9);
        Color activeRoleCol = isWater ? waterVis : paletteRoleColor(state.paletteDraft, role);
        text(std::string(paletteRoleLabel(role)), ix, py + 335.f, 11.5f, mint, 0, 1.3f);
        std::string readoutStr;
        if (isWater) {
            std::ostringstream ws;
            ws << std::fixed << std::setprecision(2) << state.paletteDraft.water.r << "  "
               << state.paletteDraft.water.g << "  " << state.paletteDraft.water.b;
            readoutStr = ws.str();
        } else {
            readoutStr = formatColorHex(activeRoleCol);
        }
        float rwText = textWidth(readoutStr, 11.5f, 2);
        mesh.rect((ix + iw - rwText - 26.f) * scale, (py + 335.f) * scale, 18.f * scale, 14.f * scale,
                  activeRoleCol.alpha(.95f));
        text(readoutStr, ix + iw - rwText, py + 335.f, 11.5f, bright, 2);

        // Slider 1: Hue
        text(isWater ? "TINT HUE" : "HUE", ix, py + 362.f, 10.5f, muted, 0, 1.2f);
        std::string hueStr = std::to_string(int(std::lround(hsl.h * 360.f)) % 360) + " deg";
        text(hueStr, ix + iw - textWidth(hueStr, 11.f, 2), py + 361.f, 11.f, bright, 2);
        gradientSlider(ix, py + 379.f, iw, hsl.h, UiAction::PaletteEditorHue,
                       hslToRgb(hsl.h, .9f, .58f), [](float t) { return hslToRgb(t, .88f, .56f); });

        // Slider 2: Saturation / Tint Strength
        text(isWater ? "TINT STRENGTH" : "SATURATION", ix, py + 410.f, 10.5f, muted, 0, 1.2f);
        std::string satStr = std::to_string(int(std::lround(hsl.s * 100.f))) + "%";
        text(satStr, ix + iw - textWidth(satStr, 11.f, 2), py + 409.f, 11.f, bright, 2);
        gradientSlider(ix, py + 427.f, iw, hsl.s, UiAction::PaletteEditorSat, activeRoleCol, [&](float t) {
            if (isWater) {
                CustomPalette tmp = state.paletteDraft;
                applyPaletteRoleSliders(tmp, 9, {hsl.h, t, hsl.l});
                return Color{clamp(tmp.water.r * .42f + .08f), clamp(tmp.water.g * .62f + .10f),
                             clamp(tmp.water.b * .74f + .10f), 1.f};
            }
            bool flora = role >= 5 && role < 9;
            float lVal = mix(flora ? .14f : .22f, flora ? .74f : .90f, hsl.l);
            return hslToRgb(hsl.h, t, lVal);
        });

        // Slider 3: Brightness / Water Brightness
        text(isWater ? "WATER BRIGHTNESS" : "BRIGHTNESS", ix, py + 458.f, 10.5f, muted, 0, 1.2f);
        std::string briStr = std::to_string(int(std::lround(hsl.l * 100.f))) + "%";
        text(briStr, ix + iw - textWidth(briStr, 11.f, 2), py + 457.f, 11.f, bright, 2);
        gradientSlider(ix, py + 475.f, iw, hsl.l, UiAction::PaletteEditorLight, activeRoleCol, [&](float t) {
            if (isWater) {
                CustomPalette tmp = state.paletteDraft;
                applyPaletteRoleSliders(tmp, 9, {hsl.h, hsl.s, t});
                return Color{clamp(tmp.water.r * .42f + .08f), clamp(tmp.water.g * .62f + .10f),
                             clamp(tmp.water.b * .74f + .10f), 1.f};
            }
            bool flora = role >= 5 && role < 9;
            float lVal = mix(flora ? .14f : .22f, flora ? .74f : .90f, t);
            return hslToRgb(hsl.h, hsl.s, lVal);
        });
        mesh.line({(px + 22.f) * scale, (py + 512.f) * scale}, {(px + pw - 22.f) * scale, (py + 512.f) * scale},
                  scale, border);

        // 6. Helpers & Save/Delete footer
        float halfW = (iw - 8.f) * .5f;
        centeredBtn(ix, py + 522.f, halfW, 30.f, "AUTO-HARMONIZE", UiAction::PaletteEditorHarmonize, false, 0,
                    mint.alpha(.85f), 11.f);
        centeredBtn(ix + halfW + 8.f, py + 522.f, halfW, 30.f, "RANDOMIZE", UiAction::PaletteEditorRandomize,
                    false, 0, mint.alpha(.85f), 11.f);

        float thirdW = (iw - 16.f) / 3.f;
        const char *saveLbl = (state.paletteDirty || state.paletteDraftIsNew) ? "SAVE *" : "SAVE";
        centeredBtn(ix, py + 562.f, thirdW, 32.f, saveLbl, UiAction::PaletteEditorSave,
                    state.paletteDirty || state.paletteDraftIsNew, 0, mint.alpha(.92f), 12.f);
        centeredBtn(ix + thirdW + 8.f, py + 562.f, thirdW, 32.f, "+ SAVE NEW", UiAction::PaletteEditorSaveNew,
                    false, 0, mint.alpha(.82f), 11.5f);
        if (isSavedCustom) {
            centeredBtn(ix + (thirdW + 8.f) * 2.f, py + 562.f, thirdW, 32.f, "DELETE",
                        UiAction::PaletteEditorDelete, false, 0, Color{1, .45f, .35f, .85f}, 11.5f);
            mesh.rect((ix + (thirdW + 8.f) * 2.f) * scale, (py + 593.f) * scale, thirdW * scale, scale,
                      Color{1, .48f, .38f, .45f});
        } else {
            centeredBtn(ix + (thirdW + 8.f) * 2.f, py + 562.f, thirdW, 32.f, "REVERT",
                        UiAction::PaletteEditorRevert, false, 0, mint.alpha(.65f), 11.5f);
        }
        scale = previousScale;
    }
    if (palettePopOpen) {
        float previousScale = scale;
        int pCount = paletteCount();
        constexpr float mw = 304.f, headerH = 28.f, itemH = 35.f, footH = 34.f;
        int maxVis = std::max(1, std::min(pCount, int((std::max(140.f, by - 32.f) - headerH - footH) / itemH)));
        maxVis = std::min(maxVis, 9);
        paletteLimit = std::max(0, pCount - maxVis);
        paletteOffset = clamp(paletteOffset, 0.f, float(paletteLimit));
        int firstPal = int(std::round(paletteOffset));
        float mh = headerH + itemH * float(maxVis) + footH;
        float mx = clamp(palBtnX, 30.f, std::max(30.f, w - 30.f - mw));
        float my = by - 12.f - mh;
        Color border{.28f, .52f, .54f, .46f};
        mesh.rect((mx - 1.f) * scale, (my - 1.f) * scale, (mw + 2.f) * scale, (mh + 2.f) * scale, border);
        mesh.rect(mx * scale, my * scale, mw * scale, mh * scale, Color{.009f, .025f, .036f, .96f});
        mesh.rect(mx * scale, my * scale, mw * scale, 1.5f * scale, mint.alpha(.78f));
        panels.push_back({mx * scale, my * scale, mw * scale, mh * scale});
        text("COLOUR PALETTE", mx + 14.f, my + 8.f, 10.f, mint, 0, 1.4f);
        std::string keyHint = paletteLimit > 0 ? "SCROLL / P" : "P / SHIFT+P";
        text(keyHint, mx + mw - 14.f - textWidth(keyHint, 9.5f, 0, .8f), my + 8.5f, 9.5f, faint, 0, .8f);
        mesh.line({(mx + 10.f) * scale, (my + headerH) * scale},
                  {(mx + mw - 10.f) * scale, (my + headerH) * scale}, scale, border);
        for (int r = 0; r < maxVis; ++r) {
            int i = firstPal + r;
            float iy = my + headerH + float(r) * itemH;
            bool isCur = i == state.palette;
            bool isHi = state.paletteMenu == i || isHovered(mx, iy, mw, itemH);
            const auto &pal = paletteAt(i);
            if (isHi || isCur)
                mesh.rect(mx * scale, iy * scale, mw * scale, itemH * scale,
                          isHi ? Color{.14f, .31f, .34f, .62f} : Color{.08f, .18f, .22f, .42f});
            if (isCur)
                mesh.rect(mx * scale, iy * scale, 3.f * scale, itemH * scale, pal.accent.alpha(.95f));
            std::string pName = std::string(pal.name);
            if (pName.size() > 19)
                pName = pName.substr(0, 18) + "..";
            text(pName, mx + 16.f, iy + (itemH - 13.f * 1.15f) * .5f, 13.f,
                 (isCur || isHi) ? bright : muted);
            float dotsRight = paletteLimit > 0 ? (mw - 86.f) : (mw - 80.f);
            for (int s = 0; s < 5; ++s) {
                float sx = mx + dotsRight + float(s) * 14.5f;
                mesh.disc({sx * scale, (iy + itemH * .5f) * scale}, 4.5f * scale, 4.5f * scale,
                          pal.animals[size_t(s)].alpha(.95f), pal.animals[size_t(s)].alpha(.5f), 0, 12);
            }
            buttons.push_back({mx * scale, iy * scale, mw * scale, itemH * scale,
                               UiAction::SelectPalette, i});
        }
        if (paletteLimit > 0) {
            float trackH = itemH * float(maxVis) - 8.f;
            float thumbH = std::max(18.f, trackH * float(maxVis) / float(pCount));
            float trackY = my + headerH + 4.f;
            float thumbY = trackY + (trackH - thumbH) * (paletteOffset / float(paletteLimit));
            mesh.rect((mx + mw - 7.f) * scale, trackY * scale, 3.f * scale, trackH * scale, border);
            mesh.rect((mx + mw - 7.5f) * scale, thumbY * scale, 4.f * scale, thumbH * scale, mint.alpha(.85f));
        }
        float fy = my + headerH + itemH * float(maxVis);
        mesh.line({(mx + 10.f) * scale, fy * scale}, {(mx + mw - 10.f) * scale, fy * scale}, scale, border);
        bool fHov = isHovered(mx, fy, mw, footH);
        if (fHov)
            mesh.rect(mx * scale, fy * scale, mw * scale, footH * scale, Color{.12f, .27f, .31f, .55f});
        const char *editLbl = "+ CUSTOMIZE PALETTES";
        float editPad = (mw - textWidth(editLbl, 11.f, 0, .8f)) * .5f;
        text(editLbl, mx + editPad, fy + (footH - 11.f * 1.15f) * .5f, 11.f, fHov ? bright : mint, 0, .8f);
        buttons.push_back({mx * scale, fy * scale, mw * scale, footH * scale,
                           UiAction::OpenPaletteEditor, 0});
        scale = previousScale;
    }
}
void UI::buildLoading(int width, int height, float uiScale, int palette, int completed, int total, float elapsed,
                      std::string_view stage) {
    mesh.vertices.clear();
    buttons.clear();
    sliders.clear();
    panels.clear();
    if (width <= 0 || height <= 0)
        return;
    scale = std::max(.65f, std::min(width / 1440.f, height / 900.f) * clamp(uiScale, .85f, 1.30f));
    float w = width / scale, h = height / scale;
    Color bright{.82f, .91f, .88f, 1}, muted{.45f, .64f, .66f, 1}, faint{.34f, .5f, .54f, 1},
        mint = paletteAt(palette).accent;
    // Deep ocean backdrop with a soft breathing bioluminescent glow.
    mesh.rect(0, 0, float(width), float(height), Color{.007f, .018f, .028f, 1.f});
    float breathe = .5f + .5f * std::sin(elapsed * 2.1f);
    V2 center{w * .5f * scale, h * .48f * scale};
    mesh.disc(center, 440.f * scale, 260.f * scale, Color{.03f, .11f, .15f, .34f + .08f * breathe},
              Color{.007f, .018f, .028f, 0.f}, 0, 32);
    mesh.disc(center, 250.f * scale, 150.f * scale, mint.alpha(.055f + .035f * breathe), mint.alpha(0.f), 0, 28);

    float colW = std::min(500.f, std::max(280.f, w - 80.f));
    float x = (w - colW) * .5f;
    float y = h * .5f - 82.f;

    text("DIGITAL FISH TANK", x, y, 11, mint, 0, 2.7f);
    text("Compiling shaders", x - 2, y + 22, 38, bright, 1);
    text("One-time setup for your GPU. Future launches will open right away.", x, y + 75, 13, muted);

    float barY = y + 114.f;
    float barH = 4.f;
    mesh.rect(x * scale, barY * scale, colW * scale, barH * scale, Color{.09f, .20f, .25f, .88f});
    float frac = total > 0 ? clamp(float(completed) / float(total)) : 0.f;
    float fillW = colW * std::max(.04f, frac);
    mesh.rect(x * scale, barY * scale, fillW * scale, barH * scale, mint.alpha(.82f));

    // Smooth traveling shimmer across the bar so the user sees active progress during long compiles.
    float sweepCenter = std::fmod(elapsed * .52f, 1.36f) - .18f;
    float sweepHalf = .13f;
    float s0 = std::max(0.f, sweepCenter - sweepHalf) * colW;
    float s1 = std::min(1.f, sweepCenter + sweepHalf) * colW;
    if (s1 > s0)
        mesh.rect((x + s0) * scale, barY * scale, (s1 - s0) * scale, barH * scale,
                  Color{.85f, .98f, .94f, .42f});

    float pulse = .5f + .5f * std::sin(elapsed * 4.2f);
    mesh.disc({(x + 4.f) * scale, (barY + 25.f) * scale}, 3.2f * scale, 3.2f * scale,
              mint.alpha(.42f + .58f * pulse), mint.alpha(.08f), 0, 14);

    std::string status = stage.empty() ? "Preparing graphics pipelines" : std::string(stage);
    if (total > 0) {
        int current = std::min(completed + 1, total);
        status += "  (" + std::to_string(current) + " / " + std::to_string(total) + ")";
    }
    text(status, x + 16.f, barY + 18.f, 11.5f, muted);

    int secs = std::max(0, int(elapsed));
    std::ostringstream timer;
    timer << std::setfill('0') << std::setw(2) << (secs / 60) << ":" << std::setw(2) << (secs % 60);
    text(timer.str(), x + colW - 44.f, barY + 18.f, 11.5f, faint, 2);
}
} // namespace tank
