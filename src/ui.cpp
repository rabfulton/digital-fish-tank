#include "ui.hpp"
#include <SDL.h>
#include <SDL_ttf.h>
#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <stdexcept>
namespace tank {
static std::string fontPath(const char *env, std::initializer_list<const char *> paths) {
    if (auto p = std::getenv(env); p && std::filesystem::exists(p))
        return p;
    for (auto p : paths)
        if (std::filesystem::exists(p))
            return p;
    throw std::runtime_error(std::string("No usable font found. Set ") + env + " to a TrueType font path.");
}
void UI::initialize() {
    if (TTF_Init() != 0)
        throw std::runtime_error(TTF_GetError());
    std::string sans =
        fontPath("TANK_FONT",
                 {"/usr/share/fonts/TTF/DejaVuSans.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                  "/usr/share/fonts/liberation-sans/LiberationSans-Regular.ttf",
                  "/usr/share/fonts/truetype/liberation2/LiberationSans-Regular.ttf"});
    std::string serif =
        fontPath("TANK_SERIF_FONT",
                 {"/usr/share/fonts/TTF/NotoSerifNerdFont-Light.ttf", "/usr/share/fonts/TTF/DejaVuSerif.ttf",
                  "/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf",
                  "/usr/share/fonts/truetype/liberation2/LiberationSerif-Regular.ttf"});
    std::string mono =
        fontPath("TANK_MONO_FONT", {"/usr/share/fonts/TTF/DejaVuSansMono.ttf",
                                    "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
                                    "/usr/share/fonts/truetype/liberation2/LiberationMono-Regular.ttf"});
    atlas.width = 2048;
    atlas.height = 1024;
    atlas.pixels.assign(size_t(atlas.width) * atlas.height, 0);
    int cursorX = 2, cursorY = 2, rowHeight = 0;
    for (int i = 0; i < 3; i++) {
        std::string path = i == 0 ? sans : i == 1 ? serif : mono;
        TTF_Font *font = TTF_OpenFont(path.c_str(), i == 0 ? 36 : i == 1 ? 76 : 28);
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
void UI::button(float x, float y, float w, const char *label, UiAction action, bool active, int index, float h,
                float padX, Color accent, float fontSize) {
    Color col = active ? Color{.82f, .96f, .9f, 1} : Color{.5f, .68f, .71f, .94f};
    if (active) {
        mesh.rect(x * scale, y * scale, w * scale, h * scale, Color{.14f, .31f, .33f, .44f});
        mesh.rect(x * scale, (y + h - 1) * scale, w * scale, scale, accent);
    } else {
        mesh.rect(x * scale, y * scale, w * scale, h * scale, Color{.06f, .13f, .17f, .28f});
    }
    text(label, x + padX, y + (h - fontSize * 1.15f) * .5f, fontSize, col, 0, .35f);
    buttons.push_back({x * scale, y * scale, w * scale, h * scale, action, index});
}
void UI::slider(float x, float y, float w, float t, UiAction action, Color fill, int index) {
    t = clamp(t);
    float trackY = y + 10;
    mesh.rect(x * scale, trackY * scale, w * scale, 5 * scale, Color{.12f, .25f, .3f, .75f});
    mesh.rect(x * scale, trackY * scale, w * t * scale, 5 * scale, fill.alpha(.86f));
    float knobX = x + w * t;
    mesh.disc({knobX * scale, (trackY + 2.5f) * scale}, 8.f * scale, 8.f * scale,
              Color{.88f, .97f, .94f, .98f}, fill.alpha(.48f), 0, 16);
    sliders.push_back({x * scale, (y - 3) * scale, w * scale, 30 * scale, action, index});
}
void UI::swatch(float x, float y, float r, Color col, bool active, UiAction action, int index) {
    if (active) {
        mesh.disc({x * scale, y * scale}, (r + 3.5f) * scale, (r + 3.5f) * scale,
                  Color{.85f, .96f, .92f, .95f}, Color{.85f, .96f, .92f, .15f}, 0, 18);
        mesh.disc({x * scale, y * scale}, (r + 1.4f) * scale, (r + 1.4f) * scale,
                  Color{.01f, .025f, .035f, 1}, Color{.01f, .025f, .035f, 1}, 0, 18);
    }
    mesh.disc({x * scale, y * scale}, r * scale, r * scale, col.alpha(.95f), col.alpha(.75f), 0, 16);
    buttons.push_back({(x - r - 4) * scale, (y - r - 4) * scale, (r + 4) * 2 * scale, (r + 4) * 2 * scale,
                       action, index});
}
UiHit UI::hit(float x, float y) const {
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
void UI::build(const Simulation &sim, const Camera &camera, const UiState &state) {
    mesh.vertices.clear();
    buttons.clear();
    sliders.clear();
    panels.clear();
    scale = std::max(.65f, std::min(camera.width / 1440.f, camera.height / 900.f));
    float w = camera.width / scale, h = camera.height / scale;
    Color bright{.82f, .91f, .88f, 1}, muted{.45f, .64f, .66f, 1}, faint{.34f, .5f, .54f, 1},
        mint = paletteAt(state.palette).accent;
    // Soft edge shading keeps the habitat visible through the instrument overlay.
    for (int i = 0; i < 70; i++)
        mesh.rect(0, i * 2 * scale, camera.width, 2 * scale,
                  Color{.008f, .021f, .03f, .38f * (1 - i / 70.f)});
    text("DIGITAL FISH TANK", 36, 27, 11, mint, 0, 2.7f);
    text(std::string(biomes[size_t(std::clamp(state.biome, 0, int(biomes.size()) - 1))].name), 34, 48, 43,
         bright, 1);
    text("A living world, quietly unfolding.", 37, 101, 13, muted);
    mesh.disc({(w - 220) * scale, 36 * scale}, 2.5f * scale, 2.5f * scale, mint, mint.alpha(.2f), 0, 12);
    text(state.paused ? "BIOSPHERE PAUSED" : "BIOSPHERE LIVE", w - 208, 29, 11,
         state.paused ? Color{1, .67f, .35f, 1} : mint, 0, 1.4f);
    std::ostringstream clock;
    int seconds = int(sim.time);
    clock << std::setfill('0') << std::setw(2) << seconds / 3600 << ":" << std::setw(2) << seconds / 60 % 60
          << ":" << std::setw(2) << seconds % 60;
    text(clock.str(), w - 218, 51, 25, bright, 2);
    text("ELAPSED / SIMULATION", w - 218, 82, 9, faint, 0, 1.1f);
    float by = h - 122;
    mesh.rect(30 * scale, (by - 7) * scale, (w - 60) * scale, 98 * scale, Color{.008f, .02f, .029f, .64f});
    mesh.line({30 * scale, (by - 7) * scale}, {(w - 30) * scale, (by - 7) * scale}, scale,
              Color{.25f, .48f, .49f, .26f});
    panels.push_back({30 * scale, (by - 7) * scale, (w - 60) * scale, 98 * scale});
    button(38, by, 96, "1  HABITAT", UiAction::Beauty, state.mode == 0);
    button(138, by, 94, "2  DENSITY", UiAction::Density, state.mode == 1);
    button(236, by, 116, "3  REGULATION", UiAction::Regulation, state.mode == 2);
    button(360, by, 108, "C  CURRENTS", UiAction::Currents, state.currents);
    std::string paletteLabel = "P  " + std::string(paletteAt(state.palette).name);
    float paletteW = std::min(200.f, std::max(128.f, w - 958.f));
    button(476, by, paletteW, paletteLabel.c_str(), UiAction::NextPalette, true);
    button(476 + paletteW + 8, by, 124, "K  CUSTOMIZE", UiAction::Customize, state.customizer, 0, 28, 11,
           mint.alpha(.85f));
    button(w - 340, by, 92, state.paused ? "RESUME" : "PAUSE", UiAction::Pause, state.paused);
    button(w - 242, by, 30, "-", UiAction::Slower, false, 0, 28, 10);
    text(std::to_string(state.speed).substr(0, 3) + "x", w - 202, by + 6, 13, bright, 2);
    button(w - 153, by, 30, "+", UiAction::Faster, false, 0, 28, 9);
    button(w - 113, by, 73, "RESEED", UiAction::Reset);
    float itemW = (w - 100) / float(speciesCount);
    for (int i = 0; i < speciesCount; i++) {
        float x = 46 + i * itemW;
        Color col = paletteAt(state.palette).animals[size_t(i)];
        mesh.disc({x * scale, (by + 53) * scale}, 2.5f * scale, 2.5f * scale, col, col.alpha(.1f), 0, 12);
        text(std::string(speciesCatalog[size_t(i)].name), x + 12, by + 41, 10, muted, 0, .65f);
        text(std::to_string(sim.stats.counts[size_t(i)]), x + 12, by + 56, 19, bright, 2);
    }
    text("LMB  inspect / feed     RMB  tap glass     SCROLL  zoom     MMB  pan", 36, h - 21, 10, muted, 0,
         .15f);
    text("K  customize    SPACE  pause    H  help    TAB  immerse    F11  fullscreen", w - 536, h - 21, 10,
         muted, 0, .15f);
    if (!state.customizer && state.selected >= 0 && state.selected < int(sim.creatures.size())) {
        auto &c = sim.creatures[size_t(state.selected)];
        const CreatureGroup *group = c.groupId ? sim.findGroup(c.groupId) : nullptr;
        Color accentCol = group ? paletteSwatch(state.palette, group->colorSlot)
                                : paletteAt(state.palette).animals[size_t(c.species)];
        float x = w - 270, y = 145;
        mesh.rect((x - 16) * scale, (y - 13) * scale, 250 * scale, 158 * scale,
                  Color{.008f, .021f, .03f, .8f});
        mesh.rect((x - 16) * scale, (y - 13) * scale, 2 * scale, 158 * scale, accentCol.alpha(.75f));
        text("OBSERVING / " + std::to_string(c.id), x, y, 10, muted, 0, 1.1f);
        text(std::string(speciesSpec(c.species).name), x, y + 23, 15, bright);
        std::string behavior =
            c.cooldown > 0                                       ? "Recycling into the habitat"
            : c.fear > .2f                                       ? "Seeking shelter"
            : c.species == Species::Shoal && c.feedingMemory > 0 ? "Excited / feeding bloom"
            : c.species == Species::Hunter ? (c.target < 0       ? "Searching / sensing prey"
                                              : c.activity > .4f ? "Pursuit burst"
                                                                 : "Tracking / drifting")
            : c.species == Species::Medusa
                ? (c.swimDrive < .2f ? "Settling / recovering" : "Pulsing / drifting")
            : c.species == Species::Shrimp
                ? (c.swimming ? "Tail flick / relocating" : "Grazing / fanning swimmerets")
            : c.species == Species::Ribbon ? "Following nutrient traces"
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
    } else if (!state.customizer) {
        text("HABITAT  01 / PELAGIC GARDEN", 37, 153, 9, faint, 0, 1.2f);
        text("CURRENT", 37, 178, 9, muted, 0, 1.1f);
        text(std::to_string(int(length(sim.current({900, 550})))) + " cm/s", 37, 192, 17, bright, 2);
        text("NUTRIENT SATURATION", 37, 224, 9, muted, 0, .8f);
        mesh.rect(37 * scale, 244 * scale, 104 * scale, 2 * scale, muted.alpha(.22f));
        mesh.rect(37 * scale, 244 * scale, 104 * scale * clamp(sim.stats.food), 2 * scale, mint.alpha(.65f));
    }
    if (!state.notice.empty())
        text(state.notice, 37, by - 32, 12, mint);
    if (state.customizer) {
        float pw = std::min(1040.f, w - 64.f), ph = std::min(626.f, by - 122.f);
        float px = w * .5f - pw * .5f;
        float py = clamp((by - 14 - ph) * .5f + 56, 114.f, std::max(114.f, by - ph - 14));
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
        text("HABITAT STUDIO", px + 28, py + 15, 11.5f, mint, 0, 2.0f);
        text("Customize biosphere", px + 26, py + 32, 29, bright, 1);
        std::string popSummary =
            std::to_string(sim.creatures.size()) + " / " + std::to_string(Simulation::maxCreatures) + " LIFE";
        text(popSummary, rx + rw - 246, py + 35, 13.5f, muted, 2);
        button(rx + rw - 92, py + 25, 92, "CLOSE", UiAction::CloseCustomize, false, 0, 32, 18,
               mint.alpha(.7f), 13.f);
        mesh.line({(px + 26) * scale, (py + 76) * scale}, {(px + pw - 26) * scale, (py + 76) * scale}, scale,
                  border);

        // Environment strip: Biome, Palette, Soundscape toggle & Volume
        const auto &activeBiome = biomes[size_t(std::clamp(state.biome, 0, int(biomes.size()) - 1))];
        text("BIOME", px + 28, py + 86, 11.5f, muted, 0, 1.3f);
        button(px + 28, py + 104, 30, "<", UiAction::PreviousBiome, false, 0, 32, 10, mint.alpha(.7f), 13.f);
        mesh.rect((px + 62) * scale, (py + 104) * scale, (leftW - 68) * scale, 32 * scale,
                  Color{.06f, .13f, .17f, .38f});
        text(std::string(activeBiome.name), px + 76, py + 111, 14, bright);
        button(px + 28 + leftW - 30, py + 104, 30, ">", UiAction::NextBiome, false, 0, 32, 10,
               mint.alpha(.7f), 13.f);

        text("COLOUR PALETTE", rx, py + 86, 11.5f, muted, 0, 1.3f);
        button(rx, py + 104, 30, "<", UiAction::PreviousPalette, false, 0, 32, 10, mint.alpha(.7f), 13.f);
        mesh.rect((rx + 34) * scale, (py + 104) * scale, (rw - 68) * scale, 32 * scale,
                  Color{.06f, .13f, .17f, .38f});
        text(std::string(paletteAt(state.palette).name), rx + 48, py + 111, 14, bright);
        button(rx + rw - 30, py + 104, 30, ">", UiAction::NextPalette, false, 0, 32, 10, mint.alpha(.7f), 13.f);

        text("SOUNDSCAPE", px + 28, py + 147, 11.5f, muted, 0, 1.3f);
        button(px + 28, py + 165, 108, state.soundEnabled ? "SOUND ON" : "MUTED", UiAction::ToggleSound,
               state.soundEnabled, 0, 32, 13, mint.alpha(.8f), 12.5f);
        text(std::string(activeBiome.soundscape), px + 148, py + 173, 12, muted);

        text("VOLUME", rx, py + 147, 11.5f, muted, 0, 1.3f);
        text(std::to_string(int(std::round(state.soundVolume * 100))) + "%", rx + rw - 46, py + 145, 13.5f,
             state.soundEnabled ? bright : faint, 2);
        slider(rx, py + 167, rw, state.soundVolume, UiAction::SetSoundVolume,
               state.soundEnabled ? mint : faint);

        mesh.line({(px + 26) * scale, (py + 210) * scale}, {(px + pw - 26) * scale, (py + 210) * scale}, scale,
                  border);
        mesh.line({splitX * scale, (py + 220) * scale}, {splitX * scale, (py + ph - 18) * scale}, scale,
                  border);

        // Left column: Active groups list + Add species chips
        std::string groupsHeader = "ACTIVE GROUPS  (" + std::to_string(sim.groups.size()) + " / " +
                                   std::to_string(Simulation::maxGroups) + ")";
        text(groupsHeader, px + 28, py + 224, 12, mint, 0, 1.3f);
        constexpr int perPage = 6;
        int totalPages = std::max(1, (int(sim.groups.size()) + perPage - 1) / perPage);
        int page = std::clamp(state.groupPage, 0, totalPages - 1);
        if (totalPages > 1) {
            float navX = px + 28 + leftW - 96;
            button(navX, py + 218, 28, "<", UiAction::GroupPagePrev, false, 0, 26, 9, mint.alpha(.7f), 12.f);
            text(std::to_string(page + 1) + "/" + std::to_string(totalPages), navX + 34, py + 223, 12, muted, 2);
            button(navX + 68, py + 218, 28, ">", UiAction::GroupPageNext, false, 0, 26, 9, mint.alpha(.7f),
                   12.f);
        }
        // Count instances per species so repeated species show #1, #2 cleanly.
        std::array<int, speciesCount> speciesTotals{};
        for (const auto &g : sim.groups)
            speciesTotals[size_t(g.species)]++;
        std::array<int, speciesCount> speciesOrdinal{};
        std::vector<int> ordinals(sim.groups.size(), 1);
        for (size_t i = 0; i < sim.groups.size(); i++)
            ordinals[i] = ++speciesOrdinal[size_t(sim.groups[i].species)];

        int startIdx = page * perPage;
        int endIdx = std::min(int(sim.groups.size()), startIdx + perPage);
        for (int idx = startIdx; idx < endIdx; idx++) {
            const auto &g = sim.groups[size_t(idx)];
            float ry = py + 252 + (idx - startIdx) * 42;
            bool isSel = g.id == state.selectedGroup;
            Color gCol = paletteSwatch(state.palette, g.colorSlot);
            mesh.rect((px + 28) * scale, ry * scale, leftW * scale, 36 * scale,
                      isSel ? Color{.14f, .29f, .33f, .56f} : Color{.05f, .11f, .15f, .32f});
            if (isSel)
                mesh.rect((px + 28) * scale, ry * scale, 3.f * scale, 36 * scale, gCol.alpha(.95f));
            mesh.disc({(px + 46) * scale, (ry + 18.f) * scale}, 5.5f * scale, 5.5f * scale, gCol,
                      gCol.alpha(.22f), 0, 14);
            std::string label = std::string(speciesSpec(g.species).name);
            if (speciesTotals[size_t(g.species)] > 1)
                label += " #" + std::to_string(ordinals[size_t(idx)]);
            text(label, px + 60, ry + 10, 13.f, isSel ? bright : muted, 0, .3f);
            if (speciesSpec(g.species).supportsSchooling && g.schooling != SchoolingProfile::Natural)
                text(std::string(schoolingNames[size_t(g.schooling)]), px + 28 + leftW - 104, ry + 12, 10.f,
                     muted, 0, .4f);
            text(std::to_string(g.count), px + 28 + leftW - 36, ry + 9, 14.5f, isSel ? bright : muted, 2);
            buttons.push_back(
                {(px + 28) * scale, ry * scale, leftW * scale, 36 * scale, UiAction::SelectGroup, int(g.id)});
        }
        if (sim.groups.empty())
            text("No active species yet.", px + 36, py + 278, 13.5f, muted);

        // Add species section (auto-wraps cleanly for future species additions)
        text("+ ADD GROUP TO TANK", px + 28, py + 514, 11, muted, 0, 1.2f);
        constexpr int cols = 3;
        float chipGap = 8;
        float chipW = (leftW - chipGap * (cols - 1)) / cols, chipH = 32;
        for (int i = 0; i < speciesCount; i++) {
            int rIdx = i / cols, cIdx = i % cols;
            float cx = px + 28 + cIdx * (chipW + chipGap);
            float cy = py + 534 + rIdx * (chipH + chipGap);
            std::string chip = "+ " + std::string(speciesCatalog[size_t(i)].shortName);
            button(cx, cy, chipW, chip.c_str(), UiAction::AddSpecies, false, i, chipH, 12, mint.alpha(.7f),
                   12.5f);
        }

        // Right column: Selected group inspector
        const CreatureGroup *sel = sim.findGroup(state.selectedGroup);
        if (sel) {
            const auto &spec = speciesSpec(sel->species);
            Color gCol = paletteSwatch(state.palette, sel->colorSlot);
            mesh.disc({(rx + 8) * scale, (py + 236) * scale}, 6.5f * scale, 6.5f * scale, gCol,
                      gCol.alpha(.22f), 0, 16);
            std::string title = std::string(spec.name);
            int ord = 0;
            for (size_t i = 0; i < sim.groups.size(); i++)
                if (sim.groups[i].id == sel->id)
                    ord = ordinals[i];
            if (speciesTotals[size_t(sel->species)] > 1 && ord > 0)
                title += " #" + std::to_string(ord);
            text(title, rx + 24, py + 222, 21, bright);
            button(rx + rw - 102, py + 220, 102, "REMOVE", UiAction::RemoveGroup, false, int(sel->id), 32, 18,
                   Color{1, .45f, .35f, .85f}, 13.f);
            mesh.rect((rx + rw - 102) * scale, (py + 251) * scale, 102 * scale, scale,
                      Color{1, .48f, .38f, .5f});

            // 1. Primary Colour swatches
            text("PRIMARY COLOUR", rx, py + 272, 11.5f, muted, 0, 1.3f);
            text("from active palette", rx + 148, py + 272, 11.5f, faint);
            for (int slot = 0; slot < paletteSwatchCount; slot++)
                swatch(rx + 18 + slot * 56.f, py + 310, 13.5f, paletteSwatch(state.palette, slot),
                       sel->colorSlot == slot, UiAction::SetGroupColor, slot);

            // 2. Shoal / Group Size slider
            text(std::string(spec.groupLabel), rx, py + 348, 11.5f, muted, 0, 1.3f);
            std::string countRange =
                "(" + std::to_string(spec.minCount) + " - " + std::to_string(spec.maxCount) + ")";
            text(countRange, rx + 124, py + 348, 11.5f, faint);
            text(std::to_string(sel->count), rx + rw - 44, py + 344, 18, bright, 2);
            float countT = spec.maxCount > spec.minCount
                               ? float(sel->count - spec.minCount) / float(spec.maxCount - spec.minCount)
                               : 0.f;
            slider(rx, py + 374, rw, countT, UiAction::SetGroupCount, gCol, int(sel->id));

            // 3. Size Guide slider (scales natural range rather than cloning identical sizes)
            text("SIZE GUIDE", rx, py + 424, 11.5f, muted, 0, 1.3f);
            text("natural mix around target", rx + 108, py + 424, 11.5f, faint);
            std::ostringstream sz;
            sz << std::fixed << std::setprecision(2) << sel->sizeGuide << "x";
            text(sz.str(), rx + rw - 62, py + 420, 17, bright, 2);
            float sizeT = (sel->sizeGuide - spec.minSize) / std::max(.001f, spec.maxSize - spec.minSize);
            slider(rx, py + 450, rw, sizeT, UiAction::SetGroupSize, gCol, int(sel->id));

            // 4. Schooling profile (for schooling species)
            if (spec.supportsSchooling) {
                text("SCHOOLING PROFILE", rx, py + 502, 11.5f, muted, 0, 1.3f);
                float pillW = (rw - 24) / 4.f;
                for (int p = 0; p < 4; p++) {
                    button(rx + p * (pillW + 8), py + 524, pillW, schoolingNames[size_t(p)].data(),
                           UiAction::SetGroupSchooling, int(sel->schooling) == p, p, 34, 14, gCol.alpha(.85f),
                           13.f);
                }
                constexpr std::array<const char *, 4> desc = {
                    "Balanced foraging clusters with varied coast and dart gaits.",
                    "Synchronized ribbon school with strong alignment and close spacing.",
                    "Cohesive swirling bait-ball orbiting a shared moving centre.",
                    "Scattered, unhurried reef wanderers with wide personal space.",
                };
                text(desc[size_t(sel->schooling)], rx, py + 572, 12.5f, muted);
            } else {
                text("BEHAVIOUR", rx, py + 506, 11.5f, muted, 0, 1.3f);
                const char *note =
                    sel->species == Species::Medusa
                        ? "Pulsing drifters with slow axial rotation and trailing tentacles."
                    : sel->species == Species::Hunter
                        ? "Ambush predators patrolling open water in smooth banking arcs."
                    : sel->species == Species::Ribbon
                        ? "Sinuous swimmers tracing nutrient gradients through the water."
                        : "Bottom grazers darting between perches with upward tail flicks.";
                text(note, rx, py + 530, 13, muted);
            }
        } else {
            text("Select a group on the left to adjust its colour,", rx, py + 266, 14, muted);
            text("population, size range, or schooling profile.", rx, py + 292, 14, muted);
        }
    }
    if (state.help) {
        float x = w * .5f - 235, y = h * .5f - 190;
        mesh.rect((x - 24) * scale, (y - 20) * scale, 520 * scale, 372 * scale,
                  Color{.008f, .021f, .03f, .96f});
        panels.push_back({(x - 24) * scale, (y - 20) * scale, 520 * scale, 372 * scale});
        text("A small guide to the deep", x, y, 28, bright, 1);
        constexpr std::array<const char *, 11> lines = {
            "Left click a creature to observe it.",
            "Left click open water to release nutrients.",
            "Right-click the glass to scatter nearby fish.",
            "Scroll to zoom. Middle drag to explore.",
            "1 / 2 / 3   Habitat, density, regulation views.",
            "K   Open tank customizer (add/edit groups, schooling, sound).",
            "C  currents   B  bloom   P / Shift+P  colour scheme.",
            "Space   Pause.    - / +   Change simulation speed.",
            "R   Reseed the habitat.    Escape   Close overlay / quit.",
            "Tab   Hide the instruments.    F11   Fullscreen.",
            "H   Close this guide."};
        for (size_t i = 0; i < lines.size(); i++)
            text(lines[i], x, y + 51 + i * 25, 13, muted);
    }
}
} // namespace tank
