#include "Analyzer.h"

#include <algorithm>
#include <cstring>
#include <numeric>

namespace prisme
{

namespace
{
    constexpr int kLowOrder = 13, kMidOrder = 11, kHighOrder = 10;      // at 44.1 / 48 kHz
    constexpr float kSplitLowMid = 300.0f, kSplitMidHigh = 2400.0f;     // hand-over between FFT lengths
    constexpr float kHannEnbw = 1.5f;

    constexpr std::array<float, kBands> kEnvDecayMs     { 60.0f, 32.0f, 18.0f, 12.0f, 9.0f, 8.0f };
    constexpr std::array<float, kBands> kReleaseScale   { 1.25f, 1.1f, 1.0f, 0.9f, 0.75f, 0.6f };
    constexpr std::array<float, kBands> kPulseDecayMs   { 190.0f, 160.0f, 130.0f, 110.0f, 80.0f, 65.0f };
    constexpr std::array<float, kBands> kRefractoryMs   { 110.0f, 90.0f, 75.0f, 65.0f, 55.0f, 50.0f };

    float toDb (float power) noexcept    { return 10.0f * std::log10 (power + 1.0e-10f); }
    float clamp01 (float x) noexcept     { return std::min (1.0f, std::max (0.0f, x)); }

    /** One-pole coefficient reaching 63 % after `ms`. */
    float onePole (float seconds, float ms) noexcept
    {
        return ms <= 0.01f ? 1.0f : 1.0f - std::exp (-seconds * 1000.0f / ms);
    }
}

Analyzer::Analyzer() { prepare (48000.0); }

void Analyzer::prepare (double sr)
{
    sampleRate = sr > 1000.0 ? sr : 48000.0;
    rateFactor = sampleRate <= 50000.0 ? 1 : sampleRate <= 100000.0 ? 2 : 4;
    const int extraOrder = rateFactor == 1 ? 0 : rateFactor == 2 ? 1 : 2;
    hop = 256 * rateFactor;
    hopSeconds = (float) (hop / sampleRate);

    const std::array<int, 3> orders { kLowOrder + extraOrder, kMidOrder + extraOrder, kHighOrder + extraOrder };

    for (size_t i = 0; i < res.size(); ++i)
    {
        auto& r = res[i];
        r.fft = std::make_unique<Fft> (orders[i]);
        const auto n = (size_t) r.fft->size();
        r.window.resize (n);
        for (size_t k = 0; k < n; ++k)
            r.window[k] = 0.5f - 0.5f * (float) std::cos (juce::MathConstants<double>::twoPi * (double) k / (double) n);
        r.re.assign (n, 0.0f);
        r.im.assign (n, 0.0f);
        r.powL.assign (n / 2 + 1, 0.0f);
        r.powR.assign (n / 2 + 1, 0.0f);
        r.binHz = (float) (sampleRate / (double) n);
    }

    const auto longest = (size_t) res[0].fft->size();
    histL.assign (longest, 0.0f);
    histR.assign (longest, 0.0f);
    prevLogMag.assign (res[2].powL.size(), 0.0f);
    prevLogMag2.assign (res[2].powL.size(), 0.0f);
    fluxMean = 0.0f;

    buildSpectrumMaps();
    buildSmoothingKernel();

    // Linkwitz-Riley crossovers: each is two cascaded Butterworth sections. The four
    // SIMD lanes run the low-pass and high-pass of both channels at once.
    for (size_t i = 0; i < splitters.size(); ++i)
    {
        const auto w = juce::MathConstants<double>::twoPi * kCrossovers[i] / sampleRate;
        const auto alpha = std::sin (w) / std::sqrt (2.0), c = std::cos (w), a0 = 1.0 + alpha;
        const auto lp0 = (float) ((1.0 - c) * 0.5 / a0), lp1 = (float) ((1.0 - c) / a0);
        const auto hp0 = (float) ((1.0 + c) * 0.5 / a0), hp1 = (float) (-(1.0 + c) / a0);

        const auto lanes = [] (float lp, float hp)
        {
            Vec v;
            v.set (0, lp); v.set (1, lp); v.set (2, hp); v.set (3, hp);
            return v;
        };

        for (auto& s : splitters[i])
        {
            s.b0 = lanes (lp0, hp0);
            s.b1 = lanes (lp1, hp1);
            s.b2 = s.b0;
            s.a1 = Vec::expand ((float) (-2.0 * c / a0));
            s.a2 = Vec::expand ((float) ((1.0 - alpha) / a0));
            s.z1 = s.z2 = Vec::expand (0.0f);
        }
    }

    envelope.fill (0.0f);
    riseMean.fill (0.0f);
    longMax.fill (kFloorDb);
    refractory.fill (0);
    for (auto& h : envHistory) h.fill (kFloorDb);
    for (auto& h : rawDb) h.fill (kFloorDb);
    for (auto& h : fluxHistory) h.fill (kFloorDb);
    msSum = longMs = longPeak = peakHold = sumLR = sumLL = sumRR = 0.0f;

    // Autocorrelation of the analysis window, needed to undo its bias on the pitch estimate.
    acfRe.assign (longest, 0.0f);
    acfIm.assign (longest, 0.0f);
    std::copy (res[0].window.begin(), res[0].window.end(), acfRe.begin());
    res[0].fft->perform (acfRe.data(), acfIm.data());
    for (size_t k = 0; k < longest; ++k)
    {
        acfRe[k] = acfRe[k] * acfRe[k] + acfIm[k] * acfIm[k];
        acfIm[k] = 0.0f;
    }
    res[0].fft->perform (acfRe.data(), acfIm.data());
    windowAcf.resize (longest / 2);
    for (size_t k = 0; k < windowAcf.size(); ++k)
        windowAcf[k] = acfRe[k] / acfRe[0];

    const auto keepCounts = frame.onsetCount;
    frame = AnalysisFrame();
    frame.onsetCount = keepCounts;      // consumers compare counters, so they never go backwards
    hopIndex = 0;
    position = 0;
}

void Analyzer::setSettings (const AnalysisSettings& s)
{
    const bool kernelChanged = ! juce::exactlyEqual (s.smoothing, settings.smoothing);
    settings = s;
    if (kernelChanged)
        buildSmoothingKernel();
}

void Analyzer::buildSpectrumMaps()
{
    weights.clear();
    const auto bandStep = kSpecOctaves / (float) kSpecBands;

    for (size_t ri = 0; ri < res.size(); ++ri)
    {
        const auto binHz = res[ri].binHz;
        const auto lastBin = (int) res[ri].powL.size() - 1;

        for (int b = 0; b < kSpecBands; ++b)
        {
            auto& m = maps[ri][(size_t) b];
            m = {};
            const auto fc = specBandToHz ((float) b);

            // Smooth hand-over, 0.7 octave wide.
            const auto up1 = juce::jlimit (0.0f, 1.0f, 0.5f + std::log2 (fc / kSplitLowMid) / 0.7f);
            const auto up2 = juce::jlimit (0.0f, 1.0f, 0.5f + std::log2 (fc / kSplitMidHigh) / 0.7f);
            m.blend = ri == 0 ? 1.0f - up1 : ri == 1 ? up1 * (1.0f - up2) : up2;

            if (m.blend <= 0.0f || fc >= (float) sampleRate * 0.5f)
            {
                m.blend = 0.0f;
                continue;
            }

            const auto lo = fc * std::exp2 (-0.5f * bandStep) / binHz;
            const auto hi = fc * std::exp2 (0.5f * bandStep) / binHz;

            // Bin k covers [k - 0.5, k + 0.5]; weight it by how much of it lies in the band.
            m.firstBin = std::max (0, (int) std::floor (lo + 0.5f));
            const auto end = std::min (lastBin, (int) std::floor (hi + 0.5f));
            m.numBins = std::max (0, end - m.firstBin + 1);
            m.weightOffset = (int) weights.size();
            for (int k = m.firstBin; k <= end; ++k)
                weights.push_back (std::max (0.0f, std::min (hi, (float) k + 0.5f) - std::max (lo, (float) k - 0.5f)) / kHannEnbw);

            const auto pos = fc / binHz;
            m.interpBin = juce::jlimit (1, lastBin - 2, (int) pos);
            m.interpFrac = juce::jlimit (0.0f, 1.0f, pos - (float) m.interpBin);
        }
    }
}

void Analyzer::buildSmoothingKernel()
{
    const auto sigma = settings.smoothing * settings.smoothing * 8.0f;    // in 1/24 octave steps
    const auto radius = sigma < 0.15f ? 0 : (int) std::ceil (sigma * 2.5f);
    kernel.resize ((size_t) (2 * radius + 1));
    float sum = 0.0f;
    for (int i = -radius; i <= radius; ++i)
        sum += kernel[(size_t) (i + radius)] = radius == 0 ? 1.0f : std::exp (-0.5f * (float) (i * i) / (sigma * sigma));
    for (auto& k : kernel)
        k /= sum;
}

void Analyzer::runFft (Resolution& r)
{
    const auto n = (size_t) r.fft->size();
    const auto* l = histL.data() + (histL.size() - n);
    const auto* rr = histR.data() + (histR.size() - n);

    // Two real signals in one complex transform.
    for (size_t i = 0; i < n; ++i)
    {
        r.re[i] = l[i] * r.window[i];
        r.im[i] = rr[i] * r.window[i];
    }

    r.fft->perform (r.re.data(), r.im.data());

    // A full-scale sine peaks at |X| = N/4 with a Hann window; the extra 1/2 undoes the L/R separation.
    const auto norm = 0.5f * 4.0f / (float) n;
    const auto norm2 = norm * norm;
    const auto half = n / 2;
    r.powL[0] = r.re[0] * r.re[0] * norm2;
    r.powR[0] = r.im[0] * r.im[0] * norm2;

    const auto* re = r.re.data();
    const auto* im = r.im.data();
    for (size_t k = 1; k <= half; ++k)
    {
        const auto zr = re[k], zi = im[k], cr = re[n - k], ci = -im[n - k];
        const auto lr = zr + cr, li = zi + ci, dr = zr - cr, di = zi - ci;
        r.powL[k] = (lr * lr + li * li) * norm2;
        r.powR[k] = (dr * dr + di * di) * norm2;
    }
}

float Analyzer::bandPower (const Resolution&, const std::vector<float>& p, const BandMap& m) const
{
    // Wide band (several bins): true energy in the band. Narrow band (less than a bin):
    // interpolated peak level.
    float sum = 0.0f, loudest = 0.0f;
    for (int i = 0; i < m.numBins; ++i)
    {
        const auto x = p[(size_t) (m.firstBin + i)];
        const auto w = weights[(size_t) (m.weightOffset + i)];
        sum += x * w;

        // A partial near a band edge would otherwise be split in two and read 3 dB low.
        if (w >= 0.5f / kHannEnbw)
            loudest = std::max (loudest, x);
    }

    const auto* q = p.data() + m.interpBin;
    const auto a = std::sqrt (q[-1]), b = std::sqrt (q[0]), c = std::sqrt (q[1]), d = std::sqrt (q[2]);
    const auto t = m.interpFrac;
    const auto y = b + 0.5f * t * (c - a + t * (2.0f * a - 5.0f * b + 4.0f * c - d + t * (3.0f * (b - c) + d - a)));
    return std::max (std::max (sum, loudest), y > 0.0f ? y * y : 0.0f);
}

void Analyzer::computeSpectrum()
{
    // The long window moves by 3 % per hop: refreshing it every other hop loses nothing.
    if ((hopIndex & 1) == 0)
        runFft (res[0]);
    runFft (res[1]);
    runFft (res[2]);

    std::array<std::array<float, kSpecBands>, 3> mag;

    for (size_t b = 0; b < (size_t) kSpecBands; ++b)
    {
        float l = 0.0f, r = 0.0f;
        for (size_t ri = 0; ri < res.size(); ++ri)
        {
            const auto& m = maps[ri][b];
            if (m.blend > 0.0f)
            {
                l += m.blend * bandPower (res[ri], res[ri].powL, m);
                r += m.blend * bandPower (res[ri], res[ri].powR, m);
            }
        }
        mag[0][b] = std::sqrt (0.5f * (l + r));
        mag[1][b] = std::sqrt (l);
        mag[2][b] = std::sqrt (r);
    }

    const auto radius = (int) kernel.size() / 2;
    const auto attack = onePole (hopSeconds, settings.attackMs);
    std::array<float*, 3> dest { frame.v.spec.data(), frame.v.specL.data(), frame.v.specR.data() };

    for (size_t c = 0; c < 3; ++c)
    {
        auto& raw = rawDb[c];

        if (radius == 0)
        {
            for (size_t b = 0; b < (size_t) kSpecBands; ++b)
                raw[b] = toDb (mag[c][b] * mag[c][b]);
        }
        else
        {
            for (int b = 0; b < kSpecBands; ++b)
            {
                float s = 0.0f;
                for (int k = -radius; k <= radius; ++k)
                    s += kernel[(size_t) (k + radius)] * mag[c][(size_t) juce::jlimit (0, kSpecBands - 1, b + k)];
                raw[(size_t) b] = toDb (s * s);
            }
        }

        for (int b = 0; b < kSpecBands; ++b)
        {
            auto& y = dest[c][b];
            const auto x = raw[(size_t) b];
            // Lows ring longer than highs, like the sources that produce them.
            const auto scale = 1.25f - 0.65f * (float) b / (float) kSpecBands;
            y += (x - y) * (x > y ? attack : onePole (hopSeconds, settings.releaseMs * scale));
        }
    }

    // Energy that was not there 2 hops ago.
    const auto fluxDecay = 1.0f - onePole (hopSeconds, 70.0f);
    const auto& old = fluxHistory[(size_t) (hopIndex & 1)];
    for (size_t b = 0; b < (size_t) kSpecBands; ++b)
    {
        const auto rise = rawDb[0][b] > -72.0f ? clamp01 ((rawDb[0][b] - std::max (old[b], -84.0f) - 2.5f) / 14.0f) : 0.0f;
        frame.v.flux[b] = std::max (frame.v.flux[b] * fluxDecay, rise);
    }
    fluxHistory[(size_t) (hopIndex & 1)] = rawDb[0];
}

void Analyzer::computeBands (const float* l, const float* r, float* const* bandMid)
{
    std::array<float, kBands> peak {};
    energyL.fill (0.0f);
    energyR.fill (0.0f);

    const auto section = [] (Biquad& s, Vec x)
    {
        const auto y = s.b0 * x + s.z1;
        s.z1 = s.b1 * x - s.a1 * y + s.z2;
        s.z2 = s.b2 * x - s.a2 * y;
        return y;
    };

    for (int i = 0; i < hop; ++i)
    {
        alignas (16) float lanes[4];
        auto restL = l[i], restR = r[i];

        for (size_t b = 0; b < (size_t) kBands; ++b)
        {
            float bl = restL, br = restR;

            if (b < splitters.size())
            {
                lanes[0] = lanes[2] = restL;
                lanes[1] = lanes[3] = restR;
                const auto y = section (splitters[b][1], section (splitters[b][0], Vec::fromRawArray (lanes)));
                y.copyToRawArray (lanes);
                bl = lanes[0];
                br = lanes[1];
                restL = lanes[2];
                restR = lanes[3];
            }

            energyL[b] += bl * bl;
            energyR[b] += br * br;
            peak[b] = std::max (peak[b], std::max (std::abs (bl), std::abs (br)));
            bandMid[b][i] = 0.5f * (bl + br);
        }
    }

    const auto attack = onePole (hopSeconds, settings.attackMs);
    const auto panSpeed = onePole (hopSeconds, 90.0f);

    for (size_t b = 0; b < (size_t) kBands; ++b)
    {
        envelope[b] = std::max (peak[b], envelope[b] * (1.0f - onePole (hopSeconds, kEnvDecayMs[b])));
        const auto db = std::max (kFloorDb, toDb (envelope[b] * envelope[b]));
        frame.v.fast[b] = db;

        auto& y = frame.v.level[b];
        y += (db - y) * (db > y ? attack : onePole (hopSeconds, settings.releaseMs * kReleaseScale[b]));

        const auto total = energyL[b] + energyR[b];
        const auto pan = total > 1.0e-8f ? (energyR[b] - energyL[b]) / total : 0.0f;
        frame.v.pan[b] += (pan - frame.v.pan[b]) * panSpeed;
    }
}

void Analyzer::computeOnsets()
{
    for (size_t b = 0; b < (size_t) kBands; ++b)
    {
        const auto db = frame.v.fast[b];
        auto& history = envHistory[b];
        const auto rise = std::max (0.0f, db - std::max (-70.0f, history[(size_t) (hopIndex % 3)]));    // over 3 hops, 16 ms
        history[(size_t) (hopIndex % 3)] = db;

        longMax[b] = std::max (db, longMax[b] - 4.0f * hopSeconds);      // falls 4 dB per second
        frame.v.pulse[b] *= 1.0f - onePole (hopSeconds, kPulseDecayMs[b]);

        // riseMean is the mean square of the ordinary fluctuation of this band. Rises are clipped
        // so that regular hits do not raise the threshold against themselves.
        const auto threshold = 4.0f + 3.0f * std::sqrt (riseMean[b]);
        const auto ordinary = std::min (rise, 8.0f);
        riseMean[b] += (ordinary * ordinary - riseMean[b]) * onePole (hopSeconds, 1200.0f);

        // A loud neighbour leaks through the crossover slopes; that is not an event of this band.
        const auto below = b > 0 ? frame.v.fast[b - 1] : kFloorDb;
        const auto above = b + 1 < (size_t) kBands ? frame.v.fast[b + 1] : kFloorDb;
        const bool ownEnergy = db > std::max (below, above) - 16.0f;

        if (refractory[b] > 0)
        {
            --refractory[b];
            continue;
        }

        if (rise > threshold && db > -50.0f && db > longMax[b] - 24.0f && ownEnergy)
        {
            const auto strength = clamp01 (0.25f + rise / 24.0f) * clamp01 (1.0f + (db - longMax[b]) / 30.0f);
            frame.onsetStrength[b] = strength;
            ++frame.onsetCount[b];
            frame.v.pulse[b] = std::max (frame.v.pulse[b], strength);
            refractory[b] = (int) std::ceil (kRefractoryMs[b] * 0.001f / hopSeconds);
        }
    }

    // Broadband transients: spectral flux of the shortest FFT, ignoring partials that merely
    // drift to a neighbouring bin, relative to the recent average.
    auto& r = res[2];
    float flux = 0.0f;
    const auto bins = r.powL.size();
    const auto maxBin = std::min (bins - 1, (size_t) (16000.0f / r.binHz));
    for (size_t k = 1; k < maxBin; ++k)
    {
        const auto m = std::log1p (1000.0f * std::sqrt (0.5f * (r.powL[k] + r.powR[k])));
        const auto reference = std::max (prevLogMag2[k], std::max (prevLogMag2[k - 1], prevLogMag2[k + 1]));
        flux += std::max (0.0f, m - reference);
        r.re[k] = m;                   // scratch, reused below
    }
    flux /= (float) maxBin;
    std::swap (prevLogMag, prevLogMag2);
    std::copy_n (r.re.begin() + 1, maxBin - 1, prevLogMag.begin() + 1);

    const auto excess = clamp01 ((flux - 0.06f - 1.5f * fluxMean) * 1.6f);
    fluxMean += (flux - fluxMean) * onePole (hopSeconds, 800.0f);
    frame.v.transient = std::max (frame.v.transient * (1.0f - onePole (hopSeconds, 90.0f)), excess);
}

void Analyzer::computeDynamics (const float* l, const float* r)
{
    float ll = 0.0f, rr = 0.0f, lr = 0.0f, peak = 0.0f;
    for (int i = 0; i < hop; ++i)
    {
        ll += l[i] * l[i];
        rr += r[i] * r[i];
        lr += l[i] * r[i];
        peak = std::max (peak, std::max (std::abs (l[i]), std::abs (r[i])));
    }

    const auto inv = 1.0f / (float) hop;
    msSum += (0.5f * (ll + rr) * inv - msSum) * onePole (hopSeconds, 300.0f);
    longMs += (0.5f * (ll + rr) * inv - longMs) * onePole (hopSeconds, 3000.0f);
    peakHold = std::max (peak, peakHold * std::exp (-hopSeconds * 2.3f));       // about 20 dB/s
    longPeak = std::max (peak, longPeak * std::exp (-hopSeconds * 0.35f));      // about 3 dB/s

    frame.v.rms = std::max (kFloorDb, toDb (2.0f * msSum));                     // sine-referenced, like the spectrum
    frame.v.peak = std::max (kFloorDb, toDb (peakHold * peakHold));
    frame.v.crest = longMs > 1.0e-9f ? std::max (0.0f, toDb (longPeak * longPeak) - toDb (longMs)) : 0.0f;

    const auto k = onePole (hopSeconds, 120.0f);
    sumLL += (ll - sumLL) * k;
    sumRR += (rr - sumRR) * k;
    sumLR += (lr - sumLR) * k;
    const auto energy = std::sqrt (sumLL * sumRR);
    frame.v.correlation = energy > 1.0e-7f ? juce::jlimit (-1.0f, 1.0f, sumLR / energy) : 0.0f;
}

void Analyzer::computeSpectralShape()
{
    // Centroid on the log-frequency axis, i.e. where the ear places the "brightness".
    float weight = 0.0f, moment = 0.0f, logSum = 0.0f, linSum = 0.0f;
    for (size_t b = 0; b < (size_t) kSpecBands; ++b)
    {
        const auto p = std::pow (10.0f, rawDb[0][b] * 0.05f);
        weight += p;
        moment += p * (float) b;
        logSum += rawDb[0][b];
        linSum += p * p;
    }

    if (linSum > 1.0e-7f)
    {
        const auto target = specBandToHz (moment / weight);
        frame.v.centroidHz *= std::pow (target / frame.v.centroidHz, onePole (hopSeconds, 60.0f));
        const auto flat = std::pow (10.0f, logSum / kSpecBands * 0.1f) / (linSum / kSpecBands);
        frame.v.flatness += (clamp01 (flat) - frame.v.flatness) * onePole (hopSeconds, 60.0f);
    }

    // Dominant partial of each band.
    for (size_t b = 0; b < (size_t) kBands; ++b)
    {
        if (frame.v.fast[b] < -60.0f)
            continue;                                   // nothing to measure: keep the last known value

        const auto& r = res[b <= LowMid ? 0 : 1];
        const auto lo = b == 0 ? 25.0f : kCrossovers[b - 1];
        const auto hi = b == (size_t) kBands - 1 ? 16000.0f : kCrossovers[b];
        const auto first = std::max (1, (int) std::ceil (lo / r.binHz));
        const auto last = std::min ((int) r.powL.size() - 2, (int) (hi / r.binHz));

        int best = first;
        float bestPower = 0.0f;
        for (int k = first; k <= last; ++k)
        {
            const auto p = r.powL[(size_t) k] + r.powR[(size_t) k];
            if (p > bestPower) { bestPower = p; best = k; }
        }

        if (bestPower > 1.0e-9f)
        {
            const auto at = [&r] (int k) { return std::log (r.powL[(size_t) k] + r.powR[(size_t) k] + 1.0e-12f); };
            const auto a = at (best - 1), c = at (best), d = at (best + 1);
            const auto denom = a - 2.0f * c + d;
            const auto offset = std::abs (denom) > 1.0e-6f ? juce::jlimit (-0.5f, 0.5f, 0.5f * (a - d) / denom) : 0.0f;
            const auto hz = juce::jlimit (lo, hi, ((float) best + offset) * r.binHz);
            frame.v.peakHz[b] *= std::pow (hz / frame.v.peakHz[b], onePole (hopSeconds, 45.0f));
        }
    }
}

void Analyzer::computePitch()
{
    auto& r = res[0];
    const auto n = (size_t) r.fft->size();

    if (frame.v.rms < -65.0f)
    {
        frame.v.clarity *= 0.8f;
        for (auto& h : frame.v.harmonic)
            h += (kFloorDb - h) * 0.2f;
        return;
    }

    for (size_t k = 0; k <= n / 2; ++k)
    {
        const auto p = r.powL[k] + r.powR[k];
        acfRe[k] = p;
        if (k > 0 && k < n / 2)
            acfRe[n - k] = p;
    }
    std::fill (acfIm.begin(), acfIm.end(), 0.0f);
    r.fft->perform (acfRe.data(), acfIm.data());

    const auto energy = acfRe[0];
    const auto minLag = (int) (sampleRate / 1200.0);
    const auto maxLag = std::min ((int) windowAcf.size() - 2, (int) (sampleRate / 35.0));
    const auto corrected = [&] (int lag) { return acfRe[(size_t) lag] / (energy * windowAcf[(size_t) lag]); };

    float bestScore = 0.0f, bestValue = 0.0f, bestLag = 0.0f;
    auto prev = corrected (minLag - 1), cur = corrected (minLag);
    for (int lag = minLag; energy > 1.0e-9f && lag <= maxLag; ++lag)
    {
        const auto next = corrected (lag + 1);
        if (cur > prev && cur >= next && cur > 0.4f)
        {
            // A period of T also repeats at 2T, 3T...: favour the shortest one.
            const auto score = cur - 0.03f * std::log2 ((float) lag / (float) minLag);
            if (score > bestScore)
            {
                const auto denom = prev - 2.0f * cur + next;
                bestScore = score;
                bestValue = cur;
                bestLag = (float) lag + (std::abs (denom) > 1.0e-9f ? 0.5f * (prev - next) / denom : 0.0f);
            }
        }
        prev = cur;
        cur = next;
    }

    frame.v.clarity += (clamp01 (bestValue) - frame.v.clarity) * 0.45f;

    if (bestValue > 0.6f)
        frame.v.f0 = (float) sampleRate / bestLag;

    for (int h = 0; h < kHarmonics; ++h)
    {
        float db = kFloorDb;
        const auto pos = frame.v.f0 * (float) (h + 1) / r.binHz;
        const auto k = (int) std::lround (pos);
        if (bestValue > 0.6f && k > 1 && k + 2 < (int) r.powL.size())
        {
            float p = 0.0f;
            for (int j = -1 - h / 6; j <= 1 + h / 6; ++j)
                if (k + j > 0 && k + j < (int) r.powL.size())
                    p = std::max (p, 0.5f * (r.powL[(size_t) (k + j)] + r.powR[(size_t) (k + j)]));
            db = std::max (kFloorDb, toDb (p));
        }
        frame.v.harmonic[(size_t) h] += (db - frame.v.harmonic[(size_t) h]) * 0.45f;
    }
}

void Analyzer::processHop (const float* l, const float* r, AnalysisFrame& out, float* const* bandMid)
{
    const auto keep = histL.size() - (size_t) hop;
    std::memmove (histL.data(), histL.data() + hop, keep * sizeof (float));
    std::memmove (histR.data(), histR.data() + hop, keep * sizeof (float));
    std::copy_n (l, hop, histL.data() + keep);
    std::copy_n (r, hop, histR.data() + keep);

    computeSpectrum();
    computeBands (l, r, bandMid);
    computeDynamics (l, r);
    computeSpectralShape();
    if ((hopIndex & 3) == 0)        // right after a refresh of the long window
        computePitch();
    computeOnsets();

    position += hop;
    ++hopIndex;
    frame.samplePos = position;
    out = frame;
}

} // namespace prisme
