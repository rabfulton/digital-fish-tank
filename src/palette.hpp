#pragma once
#include "math.hpp"
#include <array>
#include <string_view>
namespace tank {
struct Palette {
    std::string_view name, key;
    std::array<Color, 5> animals;
    std::array<Color, 4> plants;
    Color nutrients, accent, water;
};
inline constexpr std::array<Palette, 6> palettes = {
    {{"Abyssal Garden",
      "abyssal",
      {{{.22f, .94f, .72f}, {.63f, .48f, 1}, {1, .61f, .27f}, {.98f, .38f, .58f}, {.48f, .8f, .78f}}},
      {{{.18f, .59f, .49f}, {.38f, .48f, .58f}, {.56f, .32f, .5f}, {.71f, .47f, .25f}}},
      {.37f, .65f, .45f},
      {.42f, .89f, .73f},
      {1, 1, 1}},
     {"Aurora Drift",
      "aurora",
      {{{.35f, .84f, 1.1f}, {.45f, 1, .68f}, {1, .41f, .63f}, {.78f, .55f, 1}, {.72f, .96f, .64f}}},
      {{{.18f, .52f, .62f}, {.24f, .6f, .4f}, {.45f, .31f, .7f}, {.58f, .46f, .72f}}},
      {.45f, .83f, .64f},
      {.4f, .85f, 1},
      {.72f, 1.04f, 1.16f}},
     {"Ember Reef",
      "ember",
      {{{1, .64f, .25f}, {1, .34f, .42f}, {1, .88f, .52f}, {.85f, .44f, .75f}, {.98f, .68f, .55f}}},
      {{{.68f, .35f, .18f}, {.59f, .43f, .24f}, {.68f, .23f, .35f}, {.58f, .3f, .48f}}},
      {.94f, .59f, .27f},
      {1, .67f, .36f},
      {1.4f, .65f, .54f}},
     {"Moonlit Pearl",
      "pearl",
      {{{.72f, .88f, 1}, {.87f, .77f, 1}, {1, .87f, .66f}, {.63f, .84f, .94f}, {.84f, .96f, .89f}}},
      {{{.34f, .5f, .6f}, {.43f, .56f, .65f}, {.52f, .43f, .64f}, {.56f, .6f, .65f}}},
      {.66f, .82f, .78f},
      {.73f, .86f, 1},
      {.75f, .82f, 1.08f}},
     {"Violet Bloom",
      "violet",
      {{{.87f, .39f, .93f}, {.59f, .4f, 1}, {.91f, 1, .37f}, {1, .44f, .68f}, {.45f, .82f, .96f}}},
      {{{.44f, .23f, .63f}, {.25f, .45f, .65f}, {.65f, .24f, .48f}, {.45f, .57f, .25f}}},
      {.62f, .84f, .38f},
      {.82f, .58f, 1},
      {1.24f, .63f, 1.35f}},
     {"Amber Kelp",
      "kelp",
      {{{1.35f, .226f, .032f}, {.93f, .16f, .09f}, {1.28f, .62f, .089f}, {.87f, .45f, .17f}, {.58f, .78f, .53f}}},
      {{{.39f, .43f, .09f}, {.68f, .36f, .036f}, {.18f, .39f, .078f}, {.61f, .21f, .08f}}},
      {.93f, .69f, .28f},
      {1.f, .73f, .33f},
      {.63f, 1.14f, .94f}}}};
inline const Palette &paletteAt(int index) {
    return palettes[size_t(std::clamp(index, 0, int(palettes.size()) - 1))];
}
inline constexpr int paletteSwatchCount = 7;
inline Color paletteSwatch(int paletteIndex, int slot) {
    const auto &p = paletteAt(paletteIndex);
    int s = std::clamp(slot, 0, paletteSwatchCount - 1);
    if (s < 5)
        return p.animals[size_t(s)];
    if (s == 5)
        return mix(p.accent, Color{.92f, .96f, 1}, .42f);
    return mix(p.nutrients * 1.25f, p.animals[2], .28f);
}
} // namespace tank
