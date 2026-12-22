#pragma once

#include "Palette.h"

#include <array>

namespace prisme
{

enum class ModeId { beam, spectrum, strata, halo, cymatics, fluid, terrain, line };
constexpr int kNumModes = 8;

struct ModeInfo { const char* name; const char* description; const char* variation; float variationDefault; };

constexpr std::array<ModeInfo, kNumModes> kModes
{{
    { "Beam",      "Stereo oscilloscope in space: every band winds around the axis", "Spread",     0.35f },
    { "Spectrum",  "Calibrated spectrum with peaks, stereo and harmonics",            "Fill",       0.55f },
    { "Strata",    "The real waveform of each frequency band, triggered",             "Separation", 0.45f },
    { "Halo",      "Circular spectrum, left and right, with the beam at its core",    "Radius",     0.45f },
    { "Cymatics",  "Sand on a plate vibrating at the frequencies being played",       "Layers",     0.30f },
    { "Fluid",     "A simulated fluid pushed by each frequency band",                 "Swirl",      0.45f },
    { "Terrain",   "The spectrum and its last seconds, in relief",                    "Elevation",  0.45f },
    { "Line",      "One quiet line: left above, right below",                         "Softness",   0.50f },
}};

/** Snapshot of every control, taken once per frame on the render thread. */
struct RenderSettings
{
    ModeId mode = ModeId::beam;

    // Signal
    float sensitivityDb = 0.0f, lowDb = 0.0f, midDb = 0.0f, highDb = 0.0f;
    float tiltDbPerOctave = 3.0f;
    float rangeDb = 66.0f;

    // Look
    float intensity = 1.0f, glow = 1.0f, trail = 0.40f, brightness = 1.0f, opacity = 1.0f;
    float orbit = 0.5f;                        // Beam: how much the camera travels, 0 = still, from the front
    int palette = 0;
    std::array<uint32_t, 3> customColours { kPalettes[kCustomPalette].low, kPalettes[kCustomPalette].mid, kPalettes[kCustomPalette].high };
    std::array<float, kNumModes> variation { 0.35f, 0.55f, 0.45f, 0.45f, 0.30f, 0.45f, 0.45f, 0.50f };

    bool freeze = false;
    bool highQuality = true;
};

} // namespace prisme
