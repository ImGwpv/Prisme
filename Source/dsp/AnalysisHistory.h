#pragma once

#include "AnalysisFrame.h"

#include <algorithm>
#include <mutex>
#include <vector>

namespace prisme
{

/** Timeline of recent measurements and waveforms, addressed by sample position.

    Written by the analysis thread, read by the render thread. The audio thread never
    touches it, so a short mutex is fine here. Positions keep increasing across restarts. */
class AnalysisHistory
{
public:
    enum Channel { left, right, firstBand, numChannels = firstBand + kBands };
    static constexpr int numFrames = 256;
    static constexpr int numSamples = 1 << 17;

    AnalysisHistory() : frames ((size_t) numFrames)
    {
        for (auto& c : waves)
            c.assign ((size_t) numSamples, 0.0f);
    }

    void push (AnalysisFrame frame, const float* const* channels, int n)
    {
        const std::lock_guard lock (mutex);

        for (size_t c = 0; c < waves.size(); ++c)
            for (int i = 0; i < n; ++i)
                waves[c][(size_t) ((end + i) & (numSamples - 1))] = channels[c][i];

        end += n;
        frame.samplePos = end;
        frames[(size_t) (count % numFrames)] = frame;
        ++count;
    }

    void setSampleRate (double sr)          { const std::lock_guard lock (mutex); sampleRate = sr; }
    double getSampleRate() const            { const std::lock_guard lock (mutex); return sampleRate; }
    int64_t getEnd() const                  { const std::lock_guard lock (mutex); return end; }

    /** The measurements at an exact sample position, interpolated between the two hops around it. */
    bool read (double position, AnalysisFrame& out) const
    {
        const std::lock_guard lock (mutex);
        if (count == 0)
            return false;

        const auto oldest = std::max<int64_t> (0, count - numFrames);
        auto i = count - 1;
        while (i > oldest && (double) at (i).samplePos > position)
            --i;

        const auto& a = at (i);
        const auto& b = at (std::min (i + 1, count - 1));
        const auto span = (double) (b.samplePos - a.samplePos);
        const auto t = span > 0.0 ? std::clamp ((position - (double) a.samplePos) / span, 0.0, 1.0) : 0.0;
        AnalysisFrame::interpolate (a, b, (float) t, out);
        return true;
    }

    /** Copies n samples starting at an absolute position. Anything outside the history reads as silence. */
    void readWave (int channel, int64_t start, int n, float* dest) const
    {
        const std::lock_guard lock (mutex);
        const auto& w = waves[(size_t) channel];
        const auto oldest = end - numSamples;
        for (int i = 0; i < n; ++i)
        {
            const auto p = start + i;
            dest[i] = p >= 0 && p >= oldest && p < end ? w[(size_t) (p & (numSamples - 1))] : 0.0f;
        }
    }

private:
    const AnalysisFrame& at (int64_t i) const   { return frames[(size_t) (i % numFrames)]; }

    mutable std::mutex mutex;
    std::vector<AnalysisFrame> frames;
    std::array<std::vector<float>, numChannels> waves;
    int64_t count = 0, end = 0;
    double sampleRate = 48000.0;
};

} // namespace prisme
