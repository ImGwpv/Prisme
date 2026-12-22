#pragma once

#include "AnalysisHistory.h"
#include "../gfx/RenderSettings.h"

namespace prisme
{

/** Measurements mapped to 0..1 through the user's sensitivity, tilt and range controls. */
struct Visual
{
    std::array<float, kSpecBands> spec {}, specL {}, specR {}, peak {}, flux {};
    std::array<float, kBands> band {}, fast {}, pulse {};
    float loudness = 0.0f;       // overall level, 0..1

    void update (const AnalysisFrame& f, const RenderSettings& s, float dt)
    {
        const auto trim = [&s] (float hz)
        {
            // Low / mid / high trims, blended over an octave around 200 Hz and 3 kHz.
            const auto lowToMid  = std::clamp (0.5f + std::log2 (hz / 200.0f), 0.0f, 1.0f);
            const auto midToHigh = std::clamp (0.5f + std::log2 (hz / 3000.0f), 0.0f, 1.0f);
            const auto tilt = s.tiltDbPerOctave * std::log2 (hz / 1000.0f);
            return s.sensitivityDb + tilt + s.lowDb * (1.0f - lowToMid) + s.midDb * lowToMid * (1.0f - midToHigh) + s.highDb * midToHigh;
        };
        const auto norm = [&s] (float db) { return std::clamp (1.0f + db / s.rangeDb, 0.0f, 1.0f); };

        for (int i = 0; i < kSpecBands; ++i)
        {
            const auto k = (size_t) i;
            const auto g = trim (specBandToHz ((float) i));
            spec[k]  = norm (f.v.spec[k] + g);
            specL[k] = norm (f.v.specL[k] + g);
            specR[k] = norm (f.v.specR[k] + g);
            flux[k]  = f.v.flux[k] * std::min (1.0f, spec[k] * 2.5f);

            // Peak hold: 0.8 s, then a steady fall.
            if (spec[k] >= peak[k]) { peak[k] = spec[k]; hold[k] = 0.8f; }
            else if ((hold[k] -= dt) < 0.0f) peak[k] = std::max (spec[k], peak[k] - dt * 20.0f / s.rangeDb);
        }

        for (size_t b = 0; b < (size_t) kBands; ++b)
        {
            const auto g = trim (kBandCentre[b]) + 4.0f;
            band[b] = norm (f.v.level[b] + g);
            fast[b] = norm (f.v.fast[b] + g);
            pulse[b] = f.v.pulse[b] * std::min (1.0f, fast[b] * 2.0f);
        }

        loudness = norm (f.v.rms + s.sensitivityDb + 6.0f);
    }

private:
    std::array<float, kSpecBands> hold {};
};

/** Decides which instant of the audio is on screen.

    Hosts deliver audio in bursts (one block at a time), so drawing "the latest data" would
    stutter. This clock runs at display speed and stays just far enough behind the newest
    sample that the real measurements on both sides of it are always available. */
class PlaybackClock
{
public:
    void update (int64_t newest, double sampleRate, double dt, bool frozen)
    {
        previous = position;
        if (frozen && started)
        {
            lastNewest = newest;
            return;
        }

        const auto burst = (double) (newest - lastNewest);
        lastNewest = newest;
        // Largest recent delivery, forgotten over a few seconds.
        burstSize = std::max (std::min (burst, sampleRate * 0.15), burstSize * std::exp (-dt * 0.35));

        const auto target = (double) newest - burstSize - sampleRate * 0.004;
        const auto error = target - (position + dt * sampleRate);

        if (! started || std::abs (error) > sampleRate * 0.3)
        {
            position = std::max (0.0, target);
            previous = position;
            started = true;
            return;
        }

        // Glide towards the target instead of jumping: at most 4 % faster or slower.
        const auto correction = std::clamp (error * dt * 1.5, -0.04 * dt * sampleRate, 0.04 * dt * sampleRate);
        position = std::min (position + dt * sampleRate + correction, (double) newest);
    }

    double getPosition() const noexcept   { return position; }
    double getPrevious() const noexcept   { return previous; }
    double getLatency() const noexcept    { return burstSize; }

private:
    double position = 0, previous = 0, burstSize = 512;
    int64_t lastNewest = 0;
    bool started = false;
};

} // namespace prisme
