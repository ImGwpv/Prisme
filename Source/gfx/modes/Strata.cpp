#include "Tracing.h"

namespace prisme::gfx
{

namespace
{
    class Strata final : public Mode
    {
    public:
        bool init() override      { return lines.init(); }
        void release() override   { lines.release(); }

        void render (const Frame& f, Target& out) override
        {
            // About five cycles of each band: a kick and a hi-hat become equally readable.
            static constexpr std::array<double, kBands> seconds { 0.110, 0.048, 0.017, 0.0058, 0.0020, 0.00085 };
            static constexpr std::array<float, kBands> sigma { 1.35f, 1.2f, 1.05f, 0.9f, 0.8f, 0.7f };
            static constexpr std::array<int, kBands> strands { 9, 9, 8, 7, 6, 5 };
            const auto w = (float) f.width, h = (float) f.height;
            const auto count = juce::jlimit (160, 520, f.width / 4);

            out.bind();
            for (size_t b = 0; b < (size_t) kBands; ++b)
            {
                scopes[b].update (f, (int) b, seconds[b], count);
                const auto level = f.signal.fast[b] * 0.45f + f.signal.band[b] * 0.55f;
                const auto amplitude = std::pow (level, 1.35f) * h * (0.30f - 0.032f * (float) b) * f.settings.intensity;
                const auto offset = ((float) b - 2.5f) * f.variation * h * 0.29f;
                const auto tint = (float) b / (float) (kBands - 1);
                const auto light = (0.10f + 0.95f * level + 0.7f * f.signal.pulse[b]) * (level > 0.001f ? 1.0f : 0.35f);

                for (int s = 0; s < strands[b]; ++s)
                {
                    // Strands rotate from the waveform to its quadrature: the ribbon's twist is its phase.
                    const auto k = (float) s / (float) (strands[b] - 1);
                    const auto angle = k * juce::MathConstants<float>::halfPi * 0.9f;
                    const auto c = std::cos (angle), q = std::sin (angle);
                    const auto fade = s == 0 ? 1.0f : 0.30f * (1.0f - 0.75f * k);

                    points.clear();
                    for (int i = 0; i < count; ++i)
                    {
                        const auto x = (float) i / (float) (count - 1);
                        const auto edge = std::sin (x * juce::MathConstants<float>::pi);
                        const auto taper = edge * edge * (1.5f - 0.5f * edge);
                        const auto y = (scopes[b].wave[(size_t) i] * c + scopes[b].quadrature[(size_t) i] * q) * amplitude * taper;
                        points.push_back ({ x * w, h * 0.5f + offset + y, light * fade * (0.12f + 0.88f * edge), tint });
                    }
                    lines.draw (points, sigma[b] * f.scale * (s == 0 ? 1.0f : 0.62f), f.width, f.height, f.palette);
                }
            }
        }

    private:
        LineRenderer lines;
        std::array<BandScope, kBands> scopes;
        std::vector<LineRenderer::Point> points;
    };
}

std::unique_ptr<Mode> createStrata() { return std::make_unique<Strata>(); }

} // namespace prisme::gfx
