#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <vector>

namespace prisme
{

/** Wait-free single-producer / single-consumer stereo ring.

    The audio thread only ever copies samples and bumps one atomic: no lock, no
    allocation, no system call. If the consumer falls behind, new audio is dropped
    rather than ever making the audio thread wait. */
class AudioTap
{
public:
    static constexpr int capacity = 1 << 16;

    AudioTap() : left ((size_t) capacity), right ((size_t) capacity) {}

    /** Audio thread. */
    void push (const float* l, const float* r, int n) noexcept
    {
        if (! active.load (std::memory_order_acquire))
            return;

        const auto w = writePos.load (std::memory_order_relaxed);
        const auto used = (int) (w - readPos.load (std::memory_order_acquire));
        n = std::min (n, capacity - used);

        for (int done = 0; done < n;)
        {
            const auto i = (int) ((w + (uint64_t) done) & (capacity - 1));
            const auto run = std::min (n - done, capacity - i);
            std::copy_n (l + done, run, left.data() + i);
            std::copy_n (r + done, run, right.data() + i);
            done += run;
        }

        writePos.store (w + (uint64_t) std::max (0, n), std::memory_order_release);
    }

    /** Consumer thread. */
    int available() const noexcept
    {
        return (int) (writePos.load (std::memory_order_acquire) - readPos.load (std::memory_order_relaxed));
    }

    /** Consumer thread. Reads exactly n frames; the caller checks available() first. */
    void pop (float* l, float* r, int n) noexcept
    {
        const auto p = readPos.load (std::memory_order_relaxed);

        for (int done = 0; done < n;)
        {
            const auto i = (int) ((p + (uint64_t) done) & (capacity - 1));
            const auto run = std::min (n - done, capacity - i);
            std::copy_n (left.data() + i, run, l + done);
            std::copy_n (right.data() + i, run, r + done);
            done += run;
        }

        readPos.store (p + (uint64_t) n, std::memory_order_release);
    }

    void discardAll() noexcept             { readPos.store (writePos.load (std::memory_order_acquire), std::memory_order_release); }
    void setActive (bool b) noexcept       { active.store (b, std::memory_order_release); }

    void setSampleRate (double sr) noexcept    { sampleRate.store (sr, std::memory_order_release); }
    double getSampleRate() const noexcept      { return sampleRate.load (std::memory_order_acquire); }

private:
    std::vector<float> left, right;
    alignas (64) std::atomic<uint64_t> writePos { 0 };
    alignas (64) std::atomic<uint64_t> readPos { 0 };
    alignas (64) std::atomic<bool> active { false };
    std::atomic<double> sampleRate { 48000.0 };
};

} // namespace prisme
