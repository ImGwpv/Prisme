#pragma once

#include "../Mode.h"

namespace prisme::gfx
{

/** Band-limited interpolation of sampled audio: 8-tap windowed sinc, 32 phases. */
class SincTable
{
public:
    static constexpr int taps = 8, phases = 32, margin = taps / 2;
    SincTable();
    /** data[margin] is position 0; data must extend `margin` samples beyond both ends. */
    float at (const float* data, float position) const noexcept;
private:
    std::array<float, (size_t) (taps * (phases + 1))> table;
};
const SincTable& sinc();

/** Turns the audio between two images into the path of an oscilloscope beam. Every sample is
    drawn exactly once, and the beam is brighter where it moves slowly, as on a real tube. */
class BeamTracer
{
public:
    /** u runs along what left and right share, v across it, w towards the viewer. */
    struct Sample { float u, v, w, colour; };
    static int oversampling (double sampleRate) noexcept    { return sampleRate > 60000.0 ? 2 : 4; }

    /** The path in space. Without depth, w stays at 0. The last point is the first of the next image. */
    const std::vector<Sample>& sample (const Frame&, float spread, bool depth);

    /** The path on screen, seen from the front. half is the deflection, in pixels, of a full-scale signal. */
    void trace (const Frame&, juce::Point<float> centre, juce::Point<float> half, float spread, float energy);
    const std::vector<LineRenderer::Point>& getPoints() const noexcept   { return points; }
private:
    std::vector<LineRenderer::Point> points;
    std::vector<Sample> samples;
    std::array<std::vector<float>, AnalysisHistory::numChannels> input;
    std::array<std::vector<float>, kBands> direct;
    float colour = 0.3f;
};

/** Triggered, normalised view of one band's waveform. The trigger picks the zero crossing that
    best matches the previous image, so a sustained note stands still instead of sliding. */
class BandScope
{
public:
    void update (const Frame&, int band, double seconds, int numPoints);
    std::vector<float> wave, quadrature;         // -1..1, the second lags by a quarter period
private:
    std::vector<float> buffer;
    std::array<float, 64> reference {};
    bool hasReference = false;
};

} // namespace prisme::gfx
