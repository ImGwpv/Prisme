#pragma once

#include <array>
#include <cmath>
#include <cstdint>

namespace prisme
{

/** Spectrum resolution: 24 points per octave over the 10 octaves 20 Hz - 20.48 kHz. */
constexpr int kSpecBands = 240;
constexpr float kSpecLowHz = 20.0f;
constexpr float kSpecOctaves = 10.0f;

/** Musical bands, split in the time domain (Linkwitz-Riley 24 dB/oct). */
constexpr int kBands = 6;
enum Band { Sub, Bass, LowMid, Mid, HighMid, High };
constexpr std::array<float, kBands - 1> kCrossovers { 60.0f, 200.0f, 500.0f, 2000.0f, 6000.0f };
constexpr std::array<float, kBands> kBandCentre { 40.0f, 110.0f, 316.0f, 1000.0f, 3464.0f, 10400.0f };

constexpr int kHarmonics = 12;
constexpr float kFloorDb = -100.0f;

inline float specBandToHz (float index)  { return kSpecLowHz * std::exp2 ((index + 0.5f) * kSpecOctaves / (float) kSpecBands); }
inline float hzToSpecNorm (float hz)     { return std::log2 (hz / kSpecLowHz) / kSpecOctaves; }

/** Everything measured for one analysis hop. All levels are dBFS (full-scale sine = 0 dB).
    Interpolating two consecutive frames is always meaningful, except for the onset counters. */
struct AnalysisFrame
{
    int64_t samplePos = 0;

    // Continuous measurements -------------------------------------------------
    struct Values
    {
        std::array<float, kSpecBands> spec, specL, specR;  // smoothed by attack/release
        std::array<float, kSpecBands> flux;                // 0..1, energy that has just appeared
        std::array<float, kBands> level;                   // attack/release applied
        std::array<float, kBands> fast;                    // near-instantaneous envelope
        std::array<float, kBands> pulse;                   // 0..1, decays after each detected onset
        std::array<float, kBands> peakHz;                  // dominant partial in the band
        std::array<float, kBands> pan;                     // -1 left .. +1 right
        std::array<float, kHarmonics> harmonic;            // level of each partial of f0
        float rms, peak, crest;
        float correlation;                                 // -1 .. +1
        float centroidHz, flatness;
        float transient;                                   // 0..1, broadband
        float f0, clarity;                                 // clarity 0..1: how periodic the signal is
    } v {};

    // Events -----------------------------------------------------------------
    std::array<uint32_t, kBands> onsetCount {};
    std::array<float, kBands> onsetStrength {};

    AnalysisFrame()
    {
        v.spec.fill (kFloorDb); v.specL.fill (kFloorDb); v.specR.fill (kFloorDb);
        v.level.fill (kFloorDb); v.fast.fill (kFloorDb); v.harmonic.fill (kFloorDb);
        v.peakHz = kBandCentre;
        v.rms = v.peak = kFloorDb;
        v.centroidHz = 1000.0f;
        v.f0 = 100.0f;
    }

    static constexpr int numValues = sizeof (Values) / sizeof (float);

    /** Linear interpolation of every measurement; events come from the earlier frame. */
    static void interpolate (const AnalysisFrame& a, const AnalysisFrame& b, float t, AnalysisFrame& out)
    {
        out.samplePos = a.samplePos;
        out.onsetCount = a.onsetCount;
        out.onsetStrength = a.onsetStrength;
        auto* pa = reinterpret_cast<const float*> (&a.v);
        auto* pb = reinterpret_cast<const float*> (&b.v);
        auto* po = reinterpret_cast<float*> (&out.v);
        for (int i = 0; i < numValues; ++i)
            po[i] = pa[i] + (pb[i] - pa[i]) * t;
    }
};

struct AnalysisSettings
{
    float attackMs = 6.0f;
    float releaseMs = 220.0f;
    float smoothing = 0.25f;    // 0 = raw 1/24 octave, 1 = about 2/3 octave
};

} // namespace prisme
