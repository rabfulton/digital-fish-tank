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
void UI::button(float x, float y, float w, const char *label, UiAction action, bool active) {
    Color col = active ? Color{.7f, .93f, .85f, 1} : Color{.44f, .61f, .64f, .9f};
    if (active)
        mesh.rect(x * scale, y * scale, w * scale, 28 * scale, Color{.15f, .32f, .32f, .36f});
    if (active)
        mesh.rect(x * scale, (y + 27) * scale, w * scale, scale, Color{.34f, .77f, .65f, .7f});
    text(label, x + 12, y + 7, 12, col, 0, .35f);
    buttons.push_back({x * scale, y * scale, w * scale, 28 * scale, action});
}
UiAction UI::hit(float x, float y) const {
    for (auto b : buttons)
        if (x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h)
            return b.action;
    return UiAction::None;
}
void UI::build(const Simulation &sim, const Camera &camera, const UiState &state) {
    mesh.vertices.clear();
    buttons.clear();
    scale = std::max(.65f, std::min(camera.width / 1440.f, camera.height / 900.f));
    float w = camera.width / scale, h = camera.height / scale;
    Color bright{.8f, .89f, .86f, 1}, muted{.43f, .62f, .64f, 1}, faint{.32f, .47f, .51f, 1},
        mint = paletteAt(state.palette).accent;
    // Soft edge shading keeps the habitat visible through the instrument overlay.
    for (int i = 0; i < 70; i++)
        mesh.rect(0, i * 2 * scale, camera.width, 2 * scale,
                  Color{.008f, .021f, .03f, .38f * (1 - i / 70.f)});
    text("DIGITAL FISH TANK", 36, 27, 11, mint, 0, 2.7f);
    text("The luminous deep", 34, 48, 43, bright, 1);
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
    button(38, by, 98, "1  HABITAT", UiAction::Beauty, state.mode == 0);
    button(140, by, 96, "2  DENSITY", UiAction::Density, state.mode == 1);
    button(240, by, 119, "3  REGULATION", UiAction::Regulation, state.mode == 2);
    button(379, by, 113, "C  CURRENTS", UiAction::Currents, state.currents);
    std::string paletteLabel = "P  " + std::string(paletteAt(state.palette).name);
    button(508, by, std::min(246.f, w - 860), paletteLabel.c_str(), UiAction::NextPalette, true);
    button(w - 340, by, 92, state.paused ? "RESUME" : "PAUSE", UiAction::Pause, state.paused);
    button(w - 242, by, 30, "-", UiAction::Slower);
    text(std::to_string(state.speed).substr(0, 3) + "x", w - 202, by + 6, 13, bright, 2);
    button(w - 153, by, 30, "+", UiAction::Faster);
    button(w - 113, by, 73, "RESEED", UiAction::Reset);
    float itemW = (w - 100) / 5;
    for (int i = 0; i < 5; i++) {
        float x = 46 + i * itemW;
        Color col = paletteAt(state.palette).animals[i];
        mesh.disc({x * scale, (by + 53) * scale}, 2.5f * scale, 2.5f * scale, col, col.alpha(.1f), 0, 12);
        text(std::string(speciesNames[i]), x + 12, by + 41, 10, muted, 0, .65f);
        text(std::to_string(sim.stats.counts[i]), x + 12, by + 56, 19, bright, 2);
    }
    text("LMB  inspect / feed     RMB  tap glass     SCROLL  zoom     MMB  pan", 36, h - 21, 10, muted, 0,
         .15f);
    text("SPACE  pause    H  help    TAB  immerse    F11  fullscreen", w - 438, h - 21, 10, muted, 0, .15f);
    if (state.selected >= 0 && state.selected < int(sim.creatures.size())) {
        auto &c = sim.creatures[state.selected];
        float x = w - 270, y = 145;
        mesh.rect((x - 16) * scale, (y - 13) * scale, 250 * scale, 158 * scale,
                  Color{.008f, .021f, .03f, .8f});
        mesh.rect((x - 16) * scale, (y - 13) * scale, 2 * scale, 158 * scale,
                  paletteAt(state.palette).animals[int(c.species)].alpha(.6f));
        text("OBSERVING / " + std::to_string(c.id), x, y, 10, muted, 0, 1.1f);
        text(std::string(speciesNames[int(c.species)]), x, y + 23, 15, bright);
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
        text(behavior, x, y + 47, 12, muted);
        text("ENERGY", x, y + 77, 9, faint, 0, 1.3f);
        mesh.rect(x * scale, (y + 94) * scale, 214 * scale, 3 * scale, Color{.12f, .23f, .25f, .6f});
        mesh.rect(x * scale, (y + 94) * scale, 214 * scale * c.energy, 3 * scale, mint.alpha(.7f));
        text("SPEED  " + std::to_string(int(length(c.v))) + "    AGE  " + std::to_string(int(c.age)) + "s", x,
             y + 111, 10, muted, 2);
    } else {
        text("HABITAT  01 / PELAGIC GARDEN", 37, 153, 9, faint, 0, 1.2f);
        text("CURRENT", 37, 178, 9, muted, 0, 1.1f);
        text(std::to_string(int(length(sim.current({900, 550})))) + " cm/s", 37, 192, 17, bright, 2);
        text("NUTRIENT SATURATION", 37, 224, 9, muted, 0, .8f);
        mesh.rect(37 * scale, 244 * scale, 104 * scale, 2 * scale, muted.alpha(.22f));
        mesh.rect(37 * scale, 244 * scale, 104 * scale * clamp(sim.stats.food), 2 * scale, mint.alpha(.65f));
    }
    if (!state.notice.empty())
        text(state.notice, 37, by - 32, 12, mint);
    if (state.help) {
        float x = w * .5f - 235, y = h * .5f - 180;
        mesh.rect((x - 24) * scale, (y - 20) * scale, 520 * scale, 348 * scale,
                  Color{.008f, .021f, .03f, .96f});
        text("A small guide to the deep", x, y, 28, bright, 1);
        constexpr std::array<const char *, 10> lines = {
            "Left click a creature to observe it.",
            "Left click open water to release nutrients.",
            "Right-click the glass to scatter nearby fish.",
            "Scroll to zoom. Middle drag to explore.",
            "1 / 2 / 3   Habitat, density, regulation views.",
            "C  currents   B  bloom   P / Shift+P  colour scheme.",
            "Space   Pause.    - / +   Change simulation speed.",
            "R   Reseed the habitat.    Escape   Clear selection / quit.",
            "Tab   Hide the instruments.    F11   Fullscreen.",
            "H   Close this guide."};
        for (size_t i = 0; i < lines.size(); i++)
            text(lines[i], x, y + 51 + i * 25, 13, muted);
    }
}
} // namespace tank
