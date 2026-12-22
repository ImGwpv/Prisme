#include "Tracing.h"

namespace prisme::gfx
{

SincTable::SincTable()
{
    for (int p = 0; p <= phases; ++p)
    {
        const auto frac = (double) p / phases;
        double sum = 0.0;
        for (int t = 0; t < taps; ++t)
        {
            const auto x = (double) (t - margin + 1) - frac;
            const auto s = std::abs (x) < 1.0e-9 ? 1.0 : std::sin (juce::MathConstants<double>::pi * x) / (juce::MathConstants<double>::pi * x);
            const auto w = std::abs (x) >= margin ? 0.0 : 0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * x / margin);
            table[(size_t) (p * taps + t)] = (float) (s * w);
            sum += s * w;
        }
        for (int t = 0; t < taps; ++t)
            table[(size_t) (p * taps + t)] /= (float) sum;
    }
}

float SincTable::at (const float* data, float position) const noexcept
{
    const auto i = (int) std::floor (position);
    const auto* k = table.data() + (size_t) juce::roundToInt ((position - (float) i) * phases) * taps;
    const auto* d = data + i + 1;                // data[margin] + (i - margin + 1)
    float y = 0.0f;
    for (int t = 0; t < taps; ++t)
        y += k[t] * d[t];
    return y;
}

const SincTable& sinc()
{
    static const SincTable t;
    return t;
}

//==============================================================================
const std::vector<BeamTracer::Sample>& BeamTracer::sample (const Frame& f, float spread, bool depth)
{
    samples.clear();
    const auto start = (int64_t) std::floor (f.previous), end = (int64_t) std::floor (f.position);
    const auto n = (int) juce::jmin<int64_t> (end - start, (int64_t) (f.sampleRate * 0.1));
    if (n <= 0)
        return samples;

    constexpr auto m = SincTable::margin;
    for (size_t c = 0; c < input.size(); ++c)
    {
        input[c].resize ((size_t) (n + 2 * m + 2));
        // Transverse deflection lags by a quarter period of its band: a pure tone draws an ellipse, not a slanted line.
        const auto delay = c < (size_t) AnalysisHistory::firstBand ? 0
                         : juce::roundToInt (f.sampleRate / (4.0 * kBandCentre[c - AnalysisHistory::firstBand]));
        f.history.readWave ((int) c, end - n - m - delay, (int) input[c].size(), input[c].data());
    }
    // In depth each band moves a quarter period ahead of its transverse deflection, so it winds
    // around the axis: the highs become fine coils riding on the slow swing of the bass.
    if (depth)
        for (size_t b = Sub; b < (size_t) kBands; ++b)
        {
            direct[b].resize (input[0].size());
            f.history.readWave (AnalysisHistory::firstBand + (int) b, end - n - m, (int) direct[b].size(), direct[b].data());
        }

    const auto& s = f.settings;
    const auto db = [] (float x) { return std::pow (10.0f, x * 0.05f); };
    const auto gain = db (s.sensitivityDb) * s.intensity;
    const auto low = db (s.lowDb), mid = db (s.midDb), high = db (s.highDb);
    // Seen from every side, the lows have to open into loops; from the front they would only blur the line.
    const auto transverse = depth ? std::array<float, kBands> { 0.75f * low, 1.10f * low, 1.6f * mid, 2.0f * mid, 3.0f * high, 3.8f * high }
                                  : std::array<float, kBands> { 0.0f, 0.30f * low, 0.9f * mid, 1.5f * mid, 2.6f * high, 3.6f * high };
    static constexpr std::array<float, kBands> emphasis { 0.5f, 0.8f, 1.6f, 3.0f, 6.0f, 10.0f };

    const auto oversample = oversampling (f.sampleRate);
    const auto total = n * oversample;
    const auto step = 1.0f / (float) oversample;
    samples.reserve ((size_t) total + 1);

    for (int i = 0; i <= total; ++i)
    {
        const auto pos = (float) i * step;
        const auto whole = (size_t) (i / oversample) + (size_t) m;

        if (i % (16 * oversample) == 0)
        {
            // Colour follows the balance of low and high content at this very moment.
            float sum = 1.0e-5f, moment = 0.0f;
            for (size_t b = 0; b < (size_t) kBands; ++b)
            {
                float peak = 0.0f;
                for (size_t k = whole; k < juce::jmin (whole + 16, input[0].size()); ++k)
                    peak = juce::jmax (peak, std::abs (input[AnalysisHistory::firstBand + b][k]));
                const auto w = peak * emphasis[b];
                sum += w;
                moment += w * (float) b / (float) (kBands - 1);
            }
            colour += (moment / sum - colour) * 0.12f;
        }

        const auto l = sinc().at (input[AnalysisHistory::left].data(), pos);
        const auto r = sinc().at (input[AnalysisHistory::right].data(), pos);
        float across = 0.0f, towards = 0.0f;
        for (size_t b = depth ? Sub : Bass; b < (size_t) kBands; ++b)
            across += transverse[b] * sinc().at (input[AnalysisHistory::firstBand + b].data(), pos);
        if (depth)
            for (size_t b = Sub; b < (size_t) kBands; ++b)
                towards += (b % 2 == 0 ? transverse[b] : -transverse[b]) * sinc().at (direct[b].data(), pos);

        constexpr auto diagonal = juce::MathConstants<float>::sqrt2 * 0.5f;
        const auto width = spread * 0.6f * juce::MathConstants<float>::sqrt2 * gain;
        Sample s { (l + r) * diagonal * gain, (r - l) * diagonal * gain + across * width, towards * width, colour };
        if (depth)
        {
            // Very loud signals bend gently towards a sphere, so the camera never ends up inside the beam.
            const auto squeeze = 1.0f / std::sqrt (1.0f + (s.u * s.u + s.v * s.v + s.w * s.w) * 0.42f);
            s.u *= squeeze; s.v *= squeeze; s.w *= squeeze;
        }
        samples.push_back (s);
    }
    return samples;
}

void BeamTracer::trace (const Frame& f, juce::Point<float> centre, juce::Point<float> half, float spread, float energy)
{
    points.clear();
    const auto perPoint = energy / (float) (f.sampleRate * oversampling (f.sampleRate));

    // Keeps very loud signals inside the frame without a hard edge.
    const auto limit = [] (float x) { const auto a = std::abs (x); return a < 0.75f ? x : std::copysign (0.75f + 0.25f * std::tanh ((a - 0.75f) * 4.0f), x); };

    constexpr auto diagonal = juce::MathConstants<float>::sqrt2 * 0.5f;
    for (const auto& s : sample (f, spread, false))
        points.push_back ({ centre.x + limit ((s.u - s.v) * diagonal) * half.x, centre.y + limit ((s.u + s.v) * diagonal) * half.y, 0.0f, s.colour });

    for (size_t i = 0; i + 1 < points.size(); ++i)
    {
        const auto dx = points[i + 1].x - points[i].x, dy = points[i + 1].y - points[i].y;
        points[i].brightness = perPoint / juce::jmax (0.04f, std::sqrt (dx * dx + dy * dy));
    }
}

//==============================================================================
void BandScope::update (const Frame& f, int band, double seconds, int numPoints)
{
    const auto sr = f.sampleRate;
    const auto period = sr / kBandCentre[(size_t) band];
    const auto window = juce::jmax (8, (int) (seconds * sr));
    const auto search = juce::jmax (4, (int) (period * 2.2));
    const auto quarter = (int) std::ceil (period * 0.25);
    constexpr auto m = SincTable::margin;

    const auto length = quarter + search + window + 2 * m + 2;
    buffer.resize ((size_t) length);
    f.history.readWave (AnalysisHistory::firstBand + band, (int64_t) f.position - length + m, length, buffer.data());

    const auto* origin = buffer.data() + quarter;           // origin[margin] is candidate start 0
    int best = 0;
    float bestScore = -1.0e9f;
    std::array<float, 64> candidate {};

    for (int i = 0; i < search; ++i)
    {
        const auto a = origin[m + i], b = origin[m + i + 1];
        if (! (a <= 0.0f && b > 0.0f))
            continue;

        float score = b - a, energy = 1.0e-9f;
        if (hasReference)
        {
            score = 0.0f;
            for (size_t k = 0; k < candidate.size(); ++k)
            {
                const auto v = origin[m + i + (int) (k * (size_t) (window - 1) / candidate.size())];
                score += v * reference[k];
                energy += v * v;
            }
            score /= std::sqrt (energy);
        }
        if (score > bestScore) { bestScore = score; best = i; }
    }

    for (size_t k = 0; k < reference.size(); ++k)
        reference[k] = origin[m + best + (int) (k * (size_t) (window - 1) / reference.size())];
    hasReference = true;

    const auto level = std::pow (10.0f, f.analysis.v.fast[(size_t) band] * 0.05f);
    float peak = juce::jmax (1.0e-4f, level);          // a decaying hit is louder at the start of the window than now
    for (int i = 0; i < window; ++i)
        peak = juce::jmax (peak, std::abs (origin[m + best + i]));
    const auto norm = 1.0f / peak;
    wave.resize ((size_t) numPoints);
    quadrature.resize ((size_t) numPoints);
    for (int i = 0; i < numPoints; ++i)
    {
        const auto p = (float) best + (float) i * (float) (window - 1) / (float) (numPoints - 1);
        wave[(size_t) i] = juce::jlimit (-1.3f, 1.3f, norm * sinc().at (origin, p));
        quadrature[(size_t) i] = juce::jlimit (-1.3f, 1.3f, norm * sinc().at (origin, juce::jmax (0.0f, p - (float) (period * 0.25)) ));
    }
}

} // namespace prisme::gfx
