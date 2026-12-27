#include "palette.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <sstream>
namespace tank {
namespace {
struct Registry {
    std::vector<CustomPalette> custom;
    std::vector<Palette> views;
    int previewIndex = -1;
    CustomPalette previewStorage;
    Palette previewView{};

    Registry() { rebuildViews(); }

    void rebuildViews() {
        views.clear();
        views.reserve(size_t(builtinPaletteCount) + custom.size());
        for (const auto &p : palettes)
            views.push_back(p);
        for (const auto &c : custom)
            views.push_back({c.name, c.id, c.animals, c.plants, c.nutrients, c.accent, c.water});
    }
    void refreshPreviewView() {
        previewView = {previewStorage.name, previewStorage.id,     previewStorage.animals,
                       previewStorage.plants, previewStorage.nutrients, previewStorage.accent,
                       previewStorage.water};
    }
};

Registry &registry() {
    static Registry reg;
    return reg;
}

bool eqIgnoreCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    return true;
}

float wrapHue(float h) {
    h = std::fmod(h, 1.f);
    return h < 0.f ? h + 1.f : h;
}
} // namespace

int paletteCount() {
    return int(registry().views.size());
}

bool isBuiltinPalette(int index) {
    return index >= 0 && index < builtinPaletteCount;
}

const Palette &paletteAt(int index) {
    auto &reg = registry();
    int clamped = std::clamp(index, 0, std::max(0, int(reg.views.size()) - 1));
    if (reg.previewIndex >= 0 && clamped == reg.previewIndex)
        return reg.previewView;
    return reg.views[size_t(clamped)];
}

int findPaletteByKey(std::string_view key) {
    const auto &views = registry().views;
    for (size_t i = 0; i < views.size(); ++i)
        if (eqIgnoreCase(views[i].key, key))
            return int(i);
    return -1;
}

int findPaletteByNameOrKey(std::string_view text) {
    const auto &views = registry().views;
    for (size_t i = 0; i < views.size(); ++i)
        if (eqIgnoreCase(views[i].key, text) || eqIgnoreCase(views[i].name, text))
            return int(i);
    return -1;
}

void setCustomPalettes(std::vector<CustomPalette> custom) {
    auto &reg = registry();
    reg.custom = std::move(custom);
    reg.rebuildViews();
}

const std::vector<CustomPalette> &customPalettes() {
    return registry().custom;
}

CustomPalette copyPaletteData(int index) {
    const auto &reg = registry();
    int clamped = std::clamp(index, 0, std::max(0, int(reg.views.size()) - 1));
    const auto &src = reg.views[size_t(clamped)];
    CustomPalette out;
    out.id = isBuiltinPalette(clamped) ? std::string{} : std::string(src.key);
    out.name = std::string(src.name);
    out.animals = src.animals;
    out.plants = src.plants;
    out.nutrients = src.nutrients;
    out.accent = src.accent;
    out.water = src.water;
    return out;
}

void setPalettePreviewOverride(int targetIndex, const CustomPalette *draft) {
    auto &reg = registry();
    if (!draft || targetIndex < 0) {
        reg.previewIndex = -1;
        return;
    }
    reg.previewIndex = std::clamp(targetIndex, 0, std::max(0, int(reg.views.size()) - 1));
    reg.previewStorage = *draft;
    reg.refreshPreviewView();
}

Color &paletteRoleColor(CustomPalette &pal, int role) {
    int r = std::clamp(role, 0, paletteRoleCount - 1);
    if (r < 5)
        return pal.animals[size_t(r)];
    if (r < 9)
        return pal.plants[size_t(r - 5)];
    if (r == 9)
        return pal.water;
    if (r == 10)
        return pal.accent;
    return pal.nutrients;
}

const Color &paletteRoleColor(const CustomPalette &pal, int role) {
    return paletteRoleColor(const_cast<CustomPalette &>(pal), role);
}

std::string_view paletteRoleLabel(int role) {
    static constexpr std::array<std::string_view, paletteRoleCount> labels = {
        "CREATURE 1", "CREATURE 2", "CREATURE 3", "CREATURE 4", "CREATURE 5", "FLORA 1",
        "FLORA 2",    "FLORA 3",    "FLORA 4",    "WATER TINT", "UI / GLOW ACCENT", "NUTRIENTS"};
    return labels[size_t(std::clamp(role, 0, paletteRoleCount - 1))];
}

Hsl rgbToHsl(Color c) {
    float r = clamp(c.r), g = clamp(c.g), b = clamp(c.b);
    float mx = std::max({r, g, b});
    float mn = std::min({r, g, b});
    float l = (mx + mn) * .5f;
    float d = mx - mn;
    if (d < 1e-5f)
        return {0.f, 0.f, l};
    float s = l > .5f ? d / std::max(1e-5f, 2.f - mx - mn) : d / std::max(1e-5f, mx + mn);
    float h = 0.f;
    if (mx == r)
        h = (g - b) / d + (g < b ? 6.f : 0.f);
    else if (mx == g)
        h = (b - r) / d + 2.f;
    else
        h = (r - g) / d + 4.f;
    h /= 6.f;
    return {wrapHue(h), clamp(s), clamp(l)};
}

Color hslToRgb(float h, float s, float l) {
    h = wrapHue(h);
    s = clamp(s);
    l = clamp(l);
    if (s < 1e-5f)
        return {l, l, l, 1.f};
    auto hue2rgb = [](float p, float q, float t) {
        t = wrapHue(t);
        if (t < 1.f / 6.f)
            return p + (q - p) * 6.f * t;
        if (t < .5f)
            return q;
        if (t < 2.f / 3.f)
            return p + (q - p) * (2.f / 3.f - t) * 6.f;
        return p;
    };
    float q = l < .5f ? l * (1.f + s) : l + s - l * s;
    float p = 2.f * l - q;
    return {hue2rgb(p, q, h + 1.f / 3.f), hue2rgb(p, q, h), hue2rgb(p, q, h - 1.f / 3.f), 1.f};
}

Hsl paletteRoleToSliders(const CustomPalette &pal, int role) {
    const Color &col = paletteRoleColor(pal, role);
    if (role == 9) {
        // Water tint is a multiplicative tint centered around {1, 1, 1}.
        float mean = std::max(.1f, (col.r + col.g + col.b) / 3.f);
        float bri = clamp((mean - .72f) / (1.28f - .72f));
        Color norm{col.r / mean, col.g / mean, col.b / mean, 1.f};
        float mx = std::max({norm.r, norm.g, norm.b});
        float mn = std::min({norm.r, norm.g, norm.b});
        float chroma = mx - mn;
        float str = clamp(chroma / .85f);
        float h = 0.f;
        if (chroma > 1e-4f) {
            if (mx == norm.r)
                h = (norm.g - norm.b) / chroma + (norm.g < norm.b ? 6.f : 0.f);
            else if (mx == norm.g)
                h = (norm.b - norm.r) / chroma + 2.f;
            else
                h = (norm.r - norm.g) / chroma + 4.f;
            h = wrapHue(h / 6.f);
        }
        return {h, str, bri};
    }
    // Preserve HDR ratio for bright built-ins like Amber Kelp / Aurora Drift.
    float peak = std::max({1.f, col.r, col.g, col.b});
    Hsl hsl = rgbToHsl({col.r / peak, col.g / peak, col.b / peak, 1.f});
    bool flora = role >= 5 && role < 9;
    float minL = flora ? .14f : .22f;
    float maxL = flora ? .74f : .90f;
    float lSlider = clamp((hsl.l - minL) / (maxL - minL));
    return {hsl.h, hsl.s, lSlider};
}

void applyPaletteRoleSliders(CustomPalette &pal, int role, Hsl sliders) {
    float h = wrapHue(sliders.h);
    float s = clamp(sliders.s);
    float l = clamp(sliders.l);
    if (role == 9) {
        Color pure = hslToRgb(h, 1.f, .55f);
        float mean = std::max(.25f, (pure.r + pure.g + pure.b) / 3.f);
        Color norm{pure.r / mean, pure.g / mean, pure.b / mean, 1.f};
        Color tinted = mix(Color{1.f, 1.f, 1.f}, norm, s * .52f);
        float bri = mix(.72f, 1.28f, l);
        pal.water = {clamp(tinted.r * bri, .35f, 1.55f), clamp(tinted.g * bri, .35f, 1.55f),
                     clamp(tinted.b * bri, .35f, 1.55f), 1.f};
        return;
    }
    bool flora = role >= 5 && role < 9;
    float minL = flora ? .14f : .22f;
    float maxL = flora ? .74f : .90f;
    paletteRoleColor(pal, role) = hslToRgb(h, s, mix(minL, maxL, l));
}

std::string formatColorHex(Color c) {
    auto byte = [](float v) { return std::clamp(int(std::lround(clamp(v) * 255.f)), 0, 255); };
    std::ostringstream out;
    out << '#' << std::uppercase << std::hex << std::setfill('0') << std::setw(2) << byte(c.r) << std::setw(2)
        << byte(c.g) << std::setw(2) << byte(c.b);
    return out.str();
}

void harmonizePalette(CustomPalette &pal) {
    Hsl a0 = rgbToHsl({clamp(pal.animals[0].r), clamp(pal.animals[0].g), clamp(pal.animals[0].b), 1.f});
    Hsl a1 = rgbToHsl({clamp(pal.animals[1].r), clamp(pal.animals[1].g), clamp(pal.animals[1].b), 1.f});
    Hsl a2 = rgbToHsl({clamp(pal.animals[2].r), clamp(pal.animals[2].g), clamp(pal.animals[2].b), 1.f});
    // Derive 4 botanical tones grounded in the creature hues at softer depth-friendly lightness.
    pal.plants[0] = hslToRgb(wrapHue(a0.h - .03f), clamp(a0.s * .68f, .24f, .64f), .38f);
    pal.plants[1] = hslToRgb(wrapHue(a1.h + .04f), clamp(a1.s * .58f, .20f, .56f), .44f);
    pal.plants[2] = hslToRgb(wrapHue(a2.h - .06f), clamp(a2.s * .56f, .22f, .55f), .42f);
    pal.plants[3] = hslToRgb(wrapHue(a0.h + .14f), clamp(a0.s * .52f, .22f, .54f), .46f);
    // Clean, legible accent for HUD & bioluminescent bounce highlights.
    pal.accent = hslToRgb(a0.h, clamp(std::max(.55f, a0.s * .92f), .45f, .92f), .68f);
    // Soft nutrient bloom glow bridging primary and tertiary hues.
    float midHue = wrapHue(a0.h + .07f);
    pal.nutrients = hslToRgb(midHue, clamp(std::max(.38f, a0.s * .72f), .32f, .76f), .56f);
    // Subtle atmospheric water tint harmonized with the primary hue.
    applyPaletteRoleSliders(pal, 9, {a0.h, .34f, .50f});
}

void randomizePalette(CustomPalette &pal, uint32_t seed) {
    auto nextF = [&](uint32_t step) {
        uint32_t h = hash(seed ^ (step * 0x9e3779b9u + 0x7f4a7c15u));
        return float(h & 0xFFFFu) / 65535.f;
    };
    float baseHue = nextF(1);
    int scheme = int(hash(seed ^ 0x517cc1b7u) % 4u);
    std::array<float, 5> offsets{};
    if (scheme == 0) // Analogous reef
        offsets = {0.f, .09f, .18f, -.11f, .46f};
    else if (scheme == 1) // Split complementary
        offsets = {0.f, .43f, .57f, .11f, -.09f};
    else if (scheme == 2) // Triadic bioluminescence
        offsets = {0.f, .33f, .66f, .14f, .48f};
    else // Warm-cool duotone
        offsets = {0.f, .06f, .50f, .56f, .24f};
    for (int i = 0; i < 5; ++i) {
        float h = wrapHue(baseHue + offsets[size_t(i)] + (nextF(uint32_t(10 + i)) - .5f) * .05f);
        float s = mix(.58f, .94f, nextF(uint32_t(20 + i)));
        float l = mix(.56f, .76f, nextF(uint32_t(30 + i)));
        pal.animals[size_t(i)] = hslToRgb(h, s, l);
    }
    harmonizePalette(pal);
}
} // namespace tank
