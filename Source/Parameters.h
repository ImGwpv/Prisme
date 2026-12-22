#pragma once

#include "dsp/AnalysisFrame.h"
#include "gfx/RenderSettings.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace prisme
{

namespace id
{
    inline constexpr auto mode = "mode", sensitivity = "sensitivity", low = "low", mid = "mid", high = "high",
                          tilt = "tilt", range = "range", attack = "attack", release = "release", smoothing = "smoothing",
                          trail = "trail", intensity = "intensity", glow = "glow", brightness = "brightness", opacity = "opacity",
                          palette = "palette", freeze = "freeze", quality = "quality", halfRate = "halfRate", orbit = "orbit";
    inline juce::String variation (int m)   { return "variation" + juce::String (m); }
}

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

/** Lock-free view of the parameters for the render thread. */
class ParameterReader
{
public:
    explicit ParameterReader (juce::AudioProcessorValueTreeState&);

    RenderSettings renderSettings() const;
    AnalysisSettings analysisSettings() const;
    bool halfRate() const    { return values.halfRate->load() > 0.5f; }

    void setCustomColour (int index, uint32_t rgb)      { custom[(size_t) index] = rgb; }
    uint32_t getCustomColour (int index) const          { return custom[(size_t) index]; }

private:
    struct
    {
        std::atomic<float> *mode, *sensitivity, *low, *mid, *high, *tilt, *range, *attack, *release, *smoothing, *trail,
                           *intensity, *glow, *brightness, *opacity, *palette, *freeze, *quality, *halfRate, *orbit;
        std::array<std::atomic<float>*, kNumModes> variation;
    } values;
    std::array<std::atomic<uint32_t>, 3> custom;
};

} // namespace prisme
