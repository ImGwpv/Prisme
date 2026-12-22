#pragma once

#include "Mode.h"

namespace prisme::gfx
{

/** Owns the GL resources and turns the analysis timeline into images. Must only be used
    on the thread where its GL context is current. */
class Renderer
{
public:
    explicit Renderer (const AnalysisHistory& h) : history (h) {}

    bool init();
    void release();

    /** Draws into the framebuffer currently bound, inside the given rectangle (GL coordinates). */
    void render (juce::Rectangle<int> area, float scale, double dt, const RenderSettings&);

    double getLatencySeconds() const noexcept   { return clock.getLatency() / juce::jmax (1.0, sampleRate); }

private:
    void updatePalette (const RenderSettings&);
    void renderBloom (int width, int height);

    const AnalysisHistory& history;
    std::array<std::unique_ptr<Mode>, kNumModes> modes;
    std::array<bool, kNumModes> modeReady {};

    PlaybackClock clock;
    AnalysisFrame frame;
    Visual visual;
    double sampleRate = 48000.0;
    std::array<uint32_t, kBands> seenOnsets {};
    bool onsetsKnown = false;

    int current = -1, outgoing = -1;
    float transition = 1.0f;

    static constexpr int bloomLevels = 6;
    std::array<Target, 2> scenes;
    std::array<Target, bloomLevels> bloom;
    Shader mixShader, downShader, upShader, compositeShader;
    Target mixed;

    DataTexture paletteTexture;
    std::array<uint32_t, 4> paletteKey {};
    std::array<float, 3> glowTint { 1, 1, 1 };
};

} // namespace prisme::gfx
