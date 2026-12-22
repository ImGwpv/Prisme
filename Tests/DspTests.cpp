// Ground-truth tests: every signal here is synthesised, so the right answer is known.
#include "dsp/AnalysisHistory.h"
#include "dsp/Analyzer.h"
#include "dsp/AudioTap.h"
#include "dsp/Visual.h"

#include <chrono>
#include <complex>
#include <cstdio>
#include <functional>
#include <random>
#include <thread>

using namespace prisme;

static int failures = 0;

static void check (bool ok, const char* what, const juce::String& detail)
{
    std::printf ("%s  %-46s %s\n", ok ? "ok  " : "FAIL", what, detail.toRawUTF8());
    if (! ok) ++failures;
}

struct Stereo { std::vector<float> l, r; };

static Stereo make (double sr, double seconds, const std::function<std::pair<double, double> (double)>& f)
{
    Stereo s;
    const auto n = (size_t) (sr * seconds);
    s.l.resize (n); s.r.resize (n);
    for (size_t i = 0; i < n; ++i)
    {
        const auto [l, r] = f ((double) i / sr);
        s.l[i] = (float) l; s.r[i] = (float) r;
    }
    return s;
}

struct Result { AnalysisFrame last; std::vector<AnalysisFrame> frames; double msPerSecond = 0; };

static Result analyse (double sr, const Stereo& s, AnalysisSettings settings = {})
{
    Analyzer a;
    a.setSettings (settings);
    a.prepare (sr);
    std::array<std::vector<float>, kBands> bands;
    std::array<float*, kBands> ptr;
    for (size_t b = 0; b < bands.size(); ++b) { bands[b].resize (2048); ptr[b] = bands[b].data(); }

    Result res;
    const auto hop = (size_t) a.getHopSize();
    const auto t0 = std::chrono::steady_clock::now();
    for (size_t i = 0; i + hop <= s.l.size(); i += hop)
    {
        a.processHop (s.l.data() + i, s.r.data() + i, res.last, ptr.data());
        res.frames.push_back (res.last);
    }
    const auto ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
    res.msPerSecond = ms / ((double) s.l.size() / sr);
    return res;
}

static double saw (double phase) { return 2.0 * (phase - std::floor (phase)) - 1.0; }
static double sine (double hz, double t) { return std::sin (juce::MathConstants<double>::twoPi * hz * t); }
static juce::String num (double v, int d = 2) { return juce::String (v, d); }

static void testFft()
{
    for (int order : { 5, 10, 11 })
    {
        const auto n = 1 << order;
        Fft fft (order);
        std::mt19937 rng (1);
        std::uniform_real_distribution<float> dist (-1, 1);
        std::vector<float> re ((size_t) n), im ((size_t) n);
        for (auto& v : re) v = dist (rng);
        for (auto& v : im) v = dist (rng);
        const auto re0 = re, im0 = im;
        fft.perform (re.data(), im.data());
        double worst = 0;
        for (int k = 0; k < n; k += 7)
        {
            std::complex<double> sum;
            for (int i = 0; i < n; ++i)
                sum += std::complex<double> (re0[(size_t) i], im0[(size_t) i])
                       * std::polar (1.0, -juce::MathConstants<double>::twoPi * (double) ((int64_t) k * i % n) / n);
            worst = std::max (worst, std::abs (sum - std::complex<double> (re[(size_t) k], im[(size_t) k])));
        }
        check (worst < 1e-3 * std::sqrt (n), "FFT matches the DFT definition", "n=" + juce::String (n) + " max error " + num (worst, 6));
    }
}

static void testSineAccuracy()
{
    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        double worstDb = 0, worstBand = 0;
        for (double hz : { 31.0, 50.0, 97.0, 220.0, 311.0, 440.0, 1000.0, 2350.0, 5000.0, 9000.0, 15000.0 })
        {
            const auto r = analyse (sr, make (sr, 0.6, [hz] (double t) { const auto x = 0.25 * sine (hz, t); return std::pair (x, x); }),
                                    { 0.5f, 100.0f, 0.0f });
            const auto& s = r.last.v.spec;
            const auto it = std::max_element (s.begin(), s.end());
            const auto expectedBand = hzToSpecNorm ((float) hz) * kSpecBands - 0.5;
            worstDb = std::max (worstDb, std::abs (*it - -12.04));
            // Below 100 Hz a semitone is narrower than one FFT bin, so allow for that physical limit.
            const auto tolerance = std::max (1.0, 24.0 * std::log2 (1.0 + 3.0 / hz));
            worstBand = std::max (worstBand, std::abs ((double) (it - s.begin()) - expectedBand) / tolerance);
        }
        check (worstDb < 1.5 && worstBand <= 1.0, "sine level and frequency, 31 Hz - 15 kHz",
               num (sr, 0) + " Hz: level error " + num (worstDb) + " dB, position " + num (worstBand) + " of tolerance");
    }
}

static void testStereo()
{
    const auto left = analyse (48000, make (48000, 0.5, [] (double t) { return std::pair (0.5 * sine (1000, t), 0.0); }));
    const auto i = (size_t) (hzToSpecNorm (1000) * kSpecBands);
    check (left.last.v.specL[i] - left.last.v.specR[i] > 60, "left-only signal stays on the left",
           "L " + num (left.last.v.specL[i]) + " dB, R " + num (left.last.v.specR[i]) + " dB");
    check (left.last.v.pan[Mid] < -0.95f, "pan of a left-only signal", num (left.last.v.pan[Mid]));

    const auto anti = analyse (48000, make (48000, 0.5, [] (double t) { const auto x = 0.5 * sine (1000, t); return std::pair (x, -x); }));
    check (anti.last.v.spec[i] > -8 && anti.last.v.correlation < -0.98f, "anti-phase audio is not cancelled",
           num (anti.last.v.spec[i]) + " dB, correlation " + num (anti.last.v.correlation));
}

static void testBands()
{
    for (size_t b = 0; b < (size_t) kBands; ++b)
    {
        const auto hz = (double) kBandCentre[b];
        const auto r = analyse (48000, make (48000, 1.0, [hz] (double t) { const auto x = 0.5 * sine (hz, t); return std::pair (x, x); }));
        float others = -200;
        for (size_t o = 0; o < (size_t) kBands; ++o)
            if (o != b) others = std::max (others, r.last.v.level[o]);
        const auto own = r.last.v.level[b];
        // Linkwitz-Riley theory: each slope attenuates by 1 / (1 + r^4).
        double expected = -6.02;
        if (b > 0) expected -= 20 * std::log10 (1 + std::pow (kCrossovers[b - 1] / hz, 4));
        if (b + 1 < (size_t) kBands) expected -= 20 * std::log10 (1 + std::pow (hz / kCrossovers[b], 4));
        check (std::abs (own - expected) < 0.7 && own - others > 10 && std::abs (r.last.v.peakHz[b] / hz - 1.0) < 0.03, "band isolation",
               num (hz, 0) + " Hz: own " + num (own, 1) + " dB (theory " + num (expected, 1) + "), loudest other " + num (others, 1) + " dB, partial read " + num (r.last.v.peakHz[b], 1) + " Hz");
    }
}

static int countOnsets (const Result& r, int band, const std::vector<double>& truth, double sr, int& matched, double& latencyMs)
{
    uint32_t last = 0;
    int total = 0;
    matched = 0;
    double sum = 0;
    for (auto& f : r.frames)
    {
        if (f.onsetCount[(size_t) band] != last)
        {
            last = f.onsetCount[(size_t) band];
            const auto t = (double) f.samplePos / sr;
            if (t < 0.1) continue;              // the start of the held notes is a genuine onset
            ++total;
            for (auto k : truth)
                if (t >= k - 0.002 && t < k + 0.05) { ++matched; sum += t - k; break; }
        }
    }
    latencyMs = matched > 0 ? 1000 * sum / matched : 0;
    return total;
}

static void testOnsets()
{
    // 125 BPM: kick on the beat, hat on the off-beat, a held bass note and a pad underneath.
    std::mt19937 rng (3);
    std::uniform_real_distribution<double> noise (-1, 1);
    const double beat = 60.0 / 125.0, length = 8.0;
    std::vector<double> kicks, hats;
    for (double t = 0.24; t < length - 0.1; t += beat) kicks.push_back (t);
    for (double t = 0.48; t < length - 0.1; t += beat) hats.push_back (t);

    const auto s = make (48000, length, [&] (double t)
    {
        double x = 0.05 * (sine (330, t) + sine (415, t) + sine (494, t)) + 0.12 * sine (98, t);
        for (auto k : kicks)
            if (t >= k && t < k + 0.3)
            {
                const auto d = t - k;
                x += 0.8 * std::exp (-d * 14) * std::sin (juce::MathConstants<double>::twoPi * (48 * d + 5.0 * (1 - std::exp (-d * 35))));
            }
        double h = 0;
        for (auto k : hats)
            if (t >= k && t < k + 0.08) h += 0.18 * std::exp (-(t - k) * 70) * noise (rng);
        return std::pair (x + h, x + h);
    });
    const auto r = analyse (48000, s);

    int matched; double latency;
    auto total = countOnsets (r, Sub, kicks, 48000, matched, latency);
    check (matched == (int) kicks.size() && total == matched, "every kick found in Sub, nothing else",
           juce::String (matched) + "/" + juce::String (kicks.size()) + ", " + juce::String (total - matched) + " false, " + num (latency, 1) + " ms after the hit");
    total = countOnsets (r, High, hats, 48000, matched, latency);
    check (matched == (int) hats.size() && total - matched <= 1, "every hat found in High, nothing else",
           juce::String (matched) + "/" + juce::String (hats.size()) + ", " + juce::String (total - matched) + " false, " + num (latency, 1) + " ms after the hit");
}

static void testNoFalseOnsets()
{
    std::mt19937 rng (5);
    std::normal_distribution<double> noise (0, 0.15);
    const auto steady = analyse (48000, make (48000, 6, [] (double t) { const auto x = 0.2 * (sine (55, t) + sine (220, t) + sine (3000, t)); return std::pair (x, x); }));
    const auto white = analyse (48000, make (48000, 6, [&] (double) { return std::pair (noise (rng), noise (rng)); }));
    uint32_t a = 0, b = 0;
    for (size_t i = 0; i < (size_t) kBands; ++i) { a += steady.last.onsetCount[i]; b += white.last.onsetCount[i]; }
    check (a <= 6, "steady tones: only the initial attack", juce::String (a) + " onsets over 6 bands in 6 s");
    juce::String each;
    for (auto c : white.last.onsetCount) each << " " << juce::String (c);
    check (b <= 12, "steady noise: no repeated onsets", juce::String (b) + " onsets over 6 bands in 6 s (" + each.trim() + ")");
}

static void testPitch()
{
    for (double hz : { 55.0, 82.41, 220.0, 440.0, 880.0 })
    {
        // Band-limited sawtooth: partial k has amplitude 1/k.
        const auto r = analyse (48000, make (48000, 0.8, [hz] (double t)
        {
            double x = 0;
            for (int k = 1; k * hz < 18000 && k < 60; ++k) x += sine (hz * k, t) / k;
            x *= 0.3;
            return std::pair (x, x);
        }));
        const auto& v = r.last.v;
        double worst = 0;
        for (int k = 1; k < 8; ++k)
            worst = std::max (worst, std::abs ((v.harmonic[0] - v.harmonic[(size_t) k]) - 20 * std::log10 (k + 1.0)));
        check (std::abs (v.f0 / hz - 1) < 0.01 && v.clarity > 0.8f && worst < 2.0, "sawtooth pitch and partials",
               num (hz, 1) + " Hz read as " + num (v.f0, 1) + ", clarity " + num (v.clarity) + ", partial error " + num (worst) + " dB");
    }

    std::mt19937 rng (9);
    std::normal_distribution<double> noise (0, 0.2);
    const auto r = analyse (48000, make (48000, 1, [&] (double) { const auto x = noise (rng); return std::pair (x, x); }));
    check (r.last.v.clarity < 0.5f, "noise has no pitch", "clarity " + num (r.last.v.clarity) + ", flatness " + num (r.last.v.flatness));
}

static void testSilenceAndExtremes()
{
    auto finite = [] (const Result& r)
    {
        for (auto& f : r.frames)
        {
            auto* p = reinterpret_cast<const float*> (&f.v);
            for (int i = 0; i < AnalysisFrame::numValues; ++i) if (! std::isfinite (p[i])) return false;
        }
        return true;
    };
    const auto silent = analyse (48000, make (48000, 0.5, [] (double) { return std::pair (0.0, 0.0); }));
    check (finite (silent) && *std::max_element (silent.last.v.spec.begin(), silent.last.v.spec.end()) < -99, "silence reads as silence", "");
    const auto hot = analyse (48000, make (48000, 0.5, [] (double t) { const auto x = 40.0 * (sine (60, t) > 0 ? 1.0 : -1.0); return std::pair (x, x); }));
    check (finite (hot), "+32 dBFS square wave stays finite", "peak " + num (hot.last.v.peak, 1) + " dB");
}

static void testTap()
{
    AudioTap tap;
    tap.setActive (true);
    constexpr int total = 4'000'000;
    std::thread producer ([&]
    {
        std::vector<float> l (512), r (512);
        std::mt19937 rng (2);
        for (int sent = 0; sent < total;)
        {
            const auto n = std::min (total - sent, 1 + (int) (rng() % 512));
            while (AudioTap::capacity - tap.available() < n) std::this_thread::yield();
            for (int i = 0; i < n; ++i) { l[(size_t) i] = (float) ((sent + i) & 0xffff); r[(size_t) i] = -l[(size_t) i]; }
            tap.push (l.data(), r.data(), n);
            sent += n;
        }
    });
    bool ok = true;
    std::vector<float> l (256), r (256);
    for (int got = 0; got + 256 <= total;)
    {
        if (tap.available() < 256) { std::this_thread::yield(); continue; }
        tap.pop (l.data(), r.data(), 256);
        for (int i = 0; i < 256; ++i) ok &= l[(size_t) i] == (float) ((got + i) & 0xffff) && r[(size_t) i] == -l[(size_t) i];
        got += 256;
    }
    producer.join();
    check (ok, "audio tap: 4 M samples across two threads", "no loss, no reordering");
}

static void testCost()
{
    for (int order : { 13, 11, 10 })
    {
        Fft fft (order);
        std::vector<float> re ((size_t) fft.size(), 0.1f), im ((size_t) fft.size(), 0.2f);
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 300; ++i) { fft.perform (re.data(), im.data()); for (auto& x : re) x *= 0.01f; for (auto& x : im) x *= 0.01f; }
        std::printf ("      FFT %d: %.1f us\n", fft.size(), std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - t0).count() / 300);
    }

    // Best of several short runs: other programs on the PC can only make it look slower.
    const auto s = make (48000, 3, [] (double t) { const auto x = 0.3 * saw (110 * t); return std::pair (x, x); });
    double best = 1e9;
    for (int i = 0; i < 8; ++i)
        best = std::min (best, analyse (48000, s, { 6, 220, 0.5f }).msPerSecond);
    check (best < 30, "analysis cost", num (best, 2) + " ms of one core per second of audio (" + num (best / 10, 2) + " %)");
}

static void testClock()
{
    // Audio lands in bursts; images must still advance evenly and never outrun the audio.
    for (int block : { 64, 512, 2048, 4096 })
        for (double fps : { 60.0, 165.0 })
        {
            PlaybackClock clock;
            std::mt19937 rng (4);
            std::uniform_real_distribution<double> jitter (-0.15, 0.15);
            const double sr = 48000, dt = 1.0 / fps;
            double worst = 0, t = 0;
            bool ahead = false;
            for (int i = 0; i < (int) (fps * 12); ++i)
            {
                t += dt;
                const auto newest = (int64_t) ((t + jitter (rng) * block / sr) * sr / block) * block;
                clock.update (newest, sr, dt, false);
                if (i > fps * 4)
                {
                    worst = std::max (worst, std::abs ((clock.getPosition() - clock.getPrevious()) / (dt * sr) - 1.0));
                    ahead |= clock.getPosition() >= (double) newest;
                }
            }
            check (worst < 0.05 && ! ahead, "even motion despite bursty audio", juce::String (block) + "-sample blocks at " + num (fps, 0)
                   + " fps: steps vary by " + num (worst * 100, 1) + " %, delay " + num (clock.getLatency() / sr * 1000 + 4, 0) + " ms");
        }
}

int main()
{
    testClock();
    testFft();
    testSineAccuracy();
    testStereo();
    testBands();
    testOnsets();
    testNoFalseOnsets();
    testPitch();
    testSilenceAndExtremes();
    testTap();
    testCost();
    std::printf ("\n%d failure(s)\n", failures);
    return failures;
}
