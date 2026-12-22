#include "../Mode.h"

namespace prisme::gfx
{

namespace
{
    class Spectrum final : public Mode
    {
    public:
        bool init() override
        {
            return shader.build ("spectrum", fullscreenVertex, R"(
in vec2 uv; out vec4 frag;
uniform sampler2D curves;            // one texel per column: level, flux, peak, side
uniform sampler2D sides;             // left, right
uniform vec2 size;
uniform float scale, fill, plotHeight, base, dbStep;
uniform vec4 partials[12];           // x, y, level
uniform float clarity;

float segment (vec2 p, vec2 a, vec2 b)
{
    vec2 d = b - a, q = p - a;
    return length (q - d * clamp (dot (q, d) / dot (d, d), 0.0, 1.0));
}
float curveDistance (sampler2D t, int channel, vec2 p)
{
    int x = int (p.x), last = int (size.x) - 1;
    float best = 1e9;
    float prev = texelFetch (t, ivec2 (clamp (x - 3, 0, last), 0), 0)[channel] * plotHeight;
    for (int i = -2; i <= 3; ++i)
    {
        float y = texelFetch (t, ivec2 (clamp (x + i, 0, last), 0), 0)[channel] * plotHeight;
        best = min (best, segment (p, vec2 (float (x + i) - 0.5, prev), vec2 (float (x + i) + 0.5, y)));
        prev = y;
    }
    return best;
}
float stroke (float d, float w) { return 1.0 - smoothstep (w - 0.6, w + 0.6, d); }

void main()
{
    vec2 p = gl_FragCoord.xy;
    p.y -= base;
    float u = p.x / size.x;
    vec4 c = texelFetch (curves, ivec2 (int (p.x), 0), 0);
    vec3 colour = pal (u);
    vec3 light = vec3 (0.0);

    // Grid: decades and their steps, then level lines.
    float decade = log2 (10.0) / 10.0, origin = log2 (100.0 / 20.0) / 10.0;
    float grid = 0.0;
    for (int d = -1; d < 3; ++d)
        for (int k = 1; k < 10; ++k)
        {
            float x = origin + decade * (float (d) + log2 (float (k)) / log2 (10.0));
            grid += (k == 1 ? 0.030 : 0.008) * (1.0 - smoothstep (0.0, 1.0, abs (p.x - x * size.x)));
        }
    if (p.y >= 0.0)
    {
        float r = fract (p.y / (dbStep * plotHeight) + 0.5) - 0.5;
        grid += 0.008 * (1.0 - smoothstep (0.0, 1.0, abs (r) * dbStep * plotHeight));
    }
    light += vec3 (grid) * smoothstep (-base, 0.0, p.y);

    if (p.y >= 0.0)
    {
        float h = c.r * plotHeight;
        float inside = clamp (h - p.y + 0.5, 0.0, 1.0);
        float up = p.y / plotHeight;                      // absolute, so columns do not band against each other

        // Body: brighter towards the top, and where energy has just arrived.
        float crest = exp (-(h - p.y) / (0.16 * plotHeight));
        light += colour * inside * (fill * (0.014 + 0.13 * up + 0.045 * crest) + c.g * crest * 0.22);

        // Left and right, visible only where they differ.
        light += colour * 0.16 * c.a * (stroke (curveDistance (sides, 0, p), 0.7 * scale) + stroke (curveDistance (sides, 1, p), 0.7 * scale));

        float d = curveDistance (curves, 0, p);
        float presence = smoothstep (0.0, 0.02, c.r);
        light += colour * presence * (0.95 + 1.6 * c.g + 0.6 * c.r) * stroke (d, 0.9 * scale);
        light += colour * smoothstep (0.0, 0.02, c.b) * 0.20 * stroke (curveDistance (curves, 2, p), 0.55 * scale);

        // Partials of the detected note.
        for (int i = 0; i < 12; ++i)
        {
            vec2 q = vec2 (partials[i].x * size.x, partials[i].y * plotHeight);
            float r = length (p - q);
            light += (colour * 0.6 + 0.4) * clarity * partials[i].z * 1.7 * (1.0 - smoothstep (2.1 * scale, 2.1 * scale + 1.2, r));
        }
    }
    else
    {
        light += colour * 0.10 * c.r * exp (p.y / (7.0 * scale));       // faint reflection above the labels
    }
    frag = vec4 (light, 1.0);
}
)");
        }

        void release() override   { shader.release(); curves.release(); sides.release(); }

        void render (const Frame& f, Target& out) override
        {
            const auto n = f.width;
            data.resize ((size_t) n * 4);
            sideData.resize ((size_t) n * 2);
            resampleSpectrum (f.signal.spec, data.data(), n, 4);
            std::array<float, kSpecBands> flux;
            for (int i = 0; i < kSpecBands; ++i)
            {
                float sum = 0.0f;
                for (int j = -6; j <= 6; ++j)
                    sum += f.signal.flux[(size_t) juce::jlimit (0, kSpecBands - 1, i + j)] * (float) (7 - std::abs (j));
                flux[(size_t) i] = sum / 49.0f;
            }
            resampleSpectrum (flux, data.data() + 1, n, 4);
            resampleSpectrum (f.signal.peak, data.data() + 2, n, 4);
            resampleSpectrum (f.signal.specL, sideData.data(), n, 2);
            resampleSpectrum (f.signal.specR, sideData.data() + 1, n, 2);
            for (size_t i = 0; i < (size_t) n; ++i)
                data[i * 4 + 3] = juce::jlimit (0.0f, 1.0f, std::abs (sideData[i * 2] - sideData[i * 2 + 1]) * 9.0f);
            curves.upload (n, 1, GL_RGBA32F, GL_RGBA, data.data(), GL_NEAREST);
            sides.upload (n, 1, GL_RG32F, GL_RG, sideData.data(), GL_NEAREST);

            const auto base = 30.0f * f.scale;
            const auto plot = ((float) f.height - base) * 0.88f;
            const auto& a = f.analysis.v;

            std::array<float, 4 * kHarmonics> partials {};
            for (size_t h = 0; h < (size_t) kHarmonics; ++h)
            {
                const auto x = hzToSpecNorm (a.f0 * (float) (h + 1));
                if (x <= 0.0f || x >= 0.98f)
                    continue;
                partials[h * 4] = x;
                partials[h * 4 + 1] = data[(size_t) juce::jlimit (0, n - 1, (int) (x * (float) n)) * 4];
                partials[h * 4 + 2] = juce::jlimit (0.0f, 1.0f, (a.harmonic[h] - a.harmonic[0] + 42.0f) / 36.0f) * juce::jmin (1.0f, partials[h * 4 + 1] * 4.0f);
            }

            out.bind();
            shader.use();
            shader.texture ("palette", 0, f.palette);
            shader.texture ("curves", 1, curves.tex);
            shader.texture ("sides", 2, sides.tex);
            shader.set ("size", (float) n, (float) f.height);
            shader.set ("scale", f.scale);
            shader.set ("fill", f.variation * 1.6f);
            shader.set ("plotHeight", plot * juce::jmin (1.0f, 0.5f + 0.5f * f.settings.intensity));
            shader.set ("base", base);
            shader.set ("dbStep", 12.0f / f.settings.rangeDb);
            shader.set ("clarity", juce::jlimit (0.0f, 1.0f, (a.clarity - 0.72f) * 5.0f));
            shader.setArray4 ("partials", partials.data(), kHarmonics);
            drawFullscreen();
        }

    private:
        Shader shader;
        DataTexture curves, sides;
        std::vector<float> data, sideData;
    };
}

std::unique_ptr<Mode> createSpectrum() { return std::make_unique<Spectrum>(); }

} // namespace prisme::gfx
