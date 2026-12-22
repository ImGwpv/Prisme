#pragma once

#include "AnalysisFrame.h"
#include "Fft.h"

#include <juce_dsp/juce_dsp.h>

#include <memory>
#include <vector>

namespace prisme
{

/** The measurement engine. Pure DSP: no threads, no locks, no knowledge of the UI.

    - Spectrum: three FFT lengths analysed on every hop and cross-faded, so the lows get
      frequency resolution (170 ms window) and the highs get time resolution (21 ms).
    - Bands: split in the time domain, so a kick shows up within one hop instead of
      waiting for half an FFT window. The split waveforms are exposed for drawing.
    - Onsets: per band, adaptive threshold.
    - Pitch: autocorrelation of the windowed signal, corrected for the window (Boersma). */
class Analyzer
{
public:
    Analyzer();

    void prepare (double sampleRate);
    void setSettings (const AnalysisSettings&);

    int getHopSize() const noexcept        { return hop; }
    double getSampleRate() const noexcept  { return sampleRate; }

    /** Consumes exactly getHopSize() samples. bandMid receives the mono (L+R)/2 waveform of each band. */
    void processHop (const float* l, const float* r, AnalysisFrame& out, float* const* bandMid);

private:
    struct Resolution
    {
        std::unique_ptr<Fft> fft;
        std::vector<float> window, re, im, powL, powR;
        float binHz = 1.0f;
    };

    struct BandMap
    {
        float blend = 0.0f;           // weight of this resolution for this band
        int firstBin = 0, numBins = 0, weightOffset = 0;
        int interpBin = 0;
        float interpFrac = 0.0f;
    };

    using Vec = juce::dsp::SIMDRegister<float>;   // lanes: L low-pass, R low-pass, L high-pass, R high-pass
    struct Biquad { Vec b0, b1, b2, a1, a2, z1, z2; };

    void buildSpectrumMaps();
    void buildSmoothingKernel();
    void runFft (Resolution&);
    float bandPower (const Resolution&, const std::vector<float>& power, const BandMap&) const;
    void computeSpectrum();
    void computeBands (const float* l, const float* r, float* const* bandMid);
    void computeOnsets();
    void computeDynamics (const float* l, const float* r);
    void computeSpectralShape();
    void computePitch();

    double sampleRate = 48000.0;
    int rateFactor = 1, hop = 256;
    float hopSeconds = 256.0f / 48000.0f;
    AnalysisSettings settings;
    AnalysisFrame frame;
    int64_t position = 0;
    int hopIndex = 0;

    // Spectrum
    std::vector<float> histL, histR;
    std::array<Resolution, 3> res;
    std::array<std::array<BandMap, kSpecBands>, 3> maps;
    std::vector<float> weights;
    std::vector<float> kernel;
    std::array<std::array<float, kSpecBands>, 3> rawDb {};       // both, L, R
    std::array<std::array<float, kSpecBands>, 3> fluxHistory {};
    std::vector<float> prevLogMag, prevLogMag2;
    float fluxMean = 0.0f;

    // Bands
    std::array<std::array<Biquad, 2>, kBands - 1> splitters;
    std::array<float, kBands> envelope {}, energyL {}, energyR {};
    std::array<std::array<float, 4>, kBands> envHistory {};
    std::array<float, kBands> riseMean {}, longMax {};
    std::array<int, kBands> refractory {};

    // Dynamics
    float msSum = 0, longMs = 0, longPeak = 0, peakHold = 0, sumLR = 0, sumLL = 0, sumRR = 0;

    // Pitch
    std::vector<float> acfRe, acfIm, windowAcf;
};

} // namespace prisme
