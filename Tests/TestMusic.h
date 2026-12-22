#pragma once

#include <juce_core/juce_core.h>

#include <array>
#include <cmath>
#include <random>
#include <vector>

/** Eight bars at 124 BPM: kick, sub and saw bass, stereo chords, a lead, hats and claps. */
inline void synthesise (std::vector<float>& l, std::vector<float>& r, double sr, double seconds)
{
    const auto n = (size_t) (sr * seconds);
    l.assign (n, 0.0f); r.assign (n, 0.0f);
    std::mt19937 rng (11);
    std::uniform_real_distribution<float> noise (-1, 1);
    constexpr auto tau = juce::MathConstants<double>::twoPi;
    const auto beat = 60.0 / 124.0;
    const auto hz = [] (double note) { return 440.0 * std::exp2 ((note - 69.0) / 12.0); };
    const auto saw = [] (double p) { return 2.0 * (p - std::floor (p)) - 1.0; };
    static constexpr std::array<int, 4> roots { 33, 29, 36, 31 };
    static constexpr std::array<std::array<int, 4>, 4> chords {{ { 57, 60, 64, 67 }, { 57, 60, 65, 69 }, { 55, 60, 64, 71 }, { 55, 59, 62, 66 } }};
    static constexpr std::array<int, 16> lead { 76, 0, 79, 0, 81, 0, 0, 79, 76, 0, 74, 0, 72, 0, 74, 0 };
    double lpL = 0, lpR = 0, bassState = 0, bassState2 = 0;
    float hpPrev = 0, hp = 0;

    for (size_t i = 0; i < n; ++i)
    {
        const auto t = (double) i / sr;
        const auto b = t / beat;
        const auto bar = (int) (b / 4) % 4;
        const auto inBeat = std::fmod (b, 1.0) * beat;
        const auto step = (int) (b * 4);
        const auto inStep = std::fmod (b * 4, 1.0) * beat / 4;
        const auto duck = 1.0 - 0.75 * std::exp (-inBeat * 9.0);

        const auto kick = 0.85 * std::exp (-inBeat * 8.0) * std::sin (tau * (47 * inBeat + 4.5 * (1 - std::exp (-inBeat * 38.0))));

        const auto bassHz = hz (roots[(size_t) bar]);
        const auto gate = (step % 4 == 0) ? 0.0 : std::exp (-inStep * 5.0);
        const auto cutoff = 0.02 + 0.09 * std::exp (-inStep * 18.0);
        bassState += cutoff * (saw (bassHz * t) + saw (bassHz * 1.004 * t) - bassState);
        bassState2 += cutoff * (bassState - bassState2);
        const auto bass = gate * (0.30 * bassState2 + 0.22 * std::sin (tau * bassHz * t));

        double cl = 0, cr = 0;
        for (size_t k = 0; k < 4; ++k)
        {
            const auto f = hz (chords[(size_t) bar][k]);
            cl += saw (f * 0.997 * t + 0.13 * (double) k) + 0.5 * saw (f * 1.004 * t);
            cr += saw (f * 1.003 * t + 0.41 * (double) k) + 0.5 * saw (f * 0.995 * t);
        }
        const auto open = 0.10 + 0.08 * std::sin (tau * t / (beat * 16));
        lpL += open * (cl - lpL); lpR += open * (cr - lpR);

        const auto note = lead[(size_t) (step % 16)];
        const auto leadEnv = note != 0 ? std::exp (-inStep * 9.0) : 0.0;
        const auto ld = leadEnv * 0.16 * (std::sin (tau * hz (note) * t) + 0.4 * std::sin (tau * 2 * hz (note) * t) + 0.2 * std::sin (tau * 3 * hz (note) * t));
        const auto pan = 0.5 + 0.35 * std::sin (tau * t / (beat * 6));

        const auto white = noise (rng);
        hp = 0.72f * (hp + white - hpPrev); hpPrev = white;
        const auto hat = 0.20 * hp * std::exp (-inStep * (step % 4 == 2 ? 22.0 : 75.0)) * (step % 2 == 0 && step % 4 == 0 ? 0.3 : 1.0);
        const auto clap = ((int) b % 2 == 1) ? 0.30 * noise (rng) * std::exp (-inBeat * 24.0) : 0.0;

        const auto intro = std::min (1.0, t * 4);
        l[i] = (float) std::tanh (intro * (kick + bass + duck * (0.050 * lpL + ld * (1 - pan) * 1.6) + 0.8 * hat + clap * 0.9) * 1.1);
        r[i] = (float) std::tanh (intro * (kick + bass + duck * (0.050 * lpR + ld * pan * 1.6) + hat + clap * 0.75) * 1.1);
    }
}
