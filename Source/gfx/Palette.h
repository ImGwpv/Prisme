#pragma once

#include <array>
#include <cstdint>

namespace prisme
{

/** Colours run from low to high frequencies. `glow` tints the halo around bright areas. */
struct Palette
{
    const char* name;
    uint32_t low, mid, high, glow;
};

constexpr std::array<Palette, 9> kPalettes
{{
    { "Solar",       0xff9a00, 0xffd400, 0xffef45, 0xff9416 },
    { "Phosphor",    0x00c936, 0x1dff4a, 0x8cff70, 0x18ff45 },
    { "Glacier",     0x1b5cff, 0x2fc4ff, 0xd8fbff, 0x2b8cff },
    { "Ember",       0xc81e1e, 0xff5a1f, 0xffc46b, 0xff3b14 },
    { "Orchid",      0x5b2bff, 0xd23cff, 0xff9ad5, 0x9a35ff },
    { "Aurora",      0x0fae8e, 0x3fe0b0, 0x9d8bff, 0x2fd0c0 },
    { "Prism",       0xff2f4e, 0xffd23c, 0x38b6ff, 0xffffff },
    { "Mono",        0xb8bcc4, 0xe6e8ec, 0xffffff, 0xdfe6f2 },
    { "Custom",      0xff7a1a, 0xff3d8b, 0x6f7bff, 0xff5a70 },
}};

constexpr int kCustomPalette = (int) kPalettes.size() - 1;

} // namespace prisme
