#pragma once

#include "../dsp/Visual.h"
#include "Gl.h"

#include <memory>

namespace prisme::gfx
{

/** Everything a mode may look at to draw one image. */
struct Frame
{
    const AnalysisFrame& analysis;
    const Visual& signal;
    const AnalysisHistory& history;
    const RenderSettings& settings;

    double position, previous;                 // on-screen instant, in samples
    double sampleRate;
    float dt;                                  // seconds of audio since the last image (0 when frozen)
    int width, height;
    float scale;                               // physical pixels per logical pixel
    float variation;
    GLuint palette;
    std::array<float, kBands> onset;           // strength of onsets that happened during this image, else 0
};

class Mode
{
public:
    virtual ~Mode() = default;
    virtual bool init() = 0;
    virtual void release() = 0;
    /** Draws linear HDR light into `out`, which is already cleared. */
    virtual void render (const Frame&, Target& out) = 0;
};

std::unique_ptr<Mode> createBeam();
std::unique_ptr<Mode> createSpectrum();
std::unique_ptr<Mode> createStrata();
std::unique_ptr<Mode> createHalo();
std::unique_ptr<Mode> createCymatics();
std::unique_ptr<Mode> createFluid();
std::unique_ptr<Mode> createTerrain();
std::unique_ptr<Mode> createLine();

/** Catmull-Rom resampling of a 240-point spectrum onto n points; margins are fractions of n left at each end. */
void resampleSpectrum (const std::array<float, kSpecBands>& source, float* dest, int n, int stride);

} // namespace prisme::gfx
