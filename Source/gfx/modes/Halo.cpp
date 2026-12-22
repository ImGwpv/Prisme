#include "Tracing.h"

namespace prisme::gfx
{

namespace
{
    constexpr int kSpokes = 120;          // per side: two per 1/6 octave
    constexpr int kRipples = 10;

    class Halo final : public Mode
    {
    public:
        bool init() override
        {
            return lines.init() && shader.build ("halo", fullscreenVertex, R"(
in vec2 uv; out vec4 frag;
uniform sampler2D spokes;            // x: frequency; r left, g right, b flux, a bass waveform
uniform vec2 size;
uniform float scale, radius, reach, wobble, idle;
uniform vec4 ripples[10];            // radius, light, colour, width
const float PI = 3.14159265;
void main()
{
    vec2 p = gl_FragCoord.xy - size * 0.5;
    float r = length (p);
    float a = atan (abs (p.x), -p.y) / PI;            // 0 at the bottom, 1 at the top, mirrored
    int channel = p.x < 0.0 ? 0 : 1;
    vec3 light = vec3 (0.0);

    float n = 120.0;
    float ring = radius + texture (spokes, vec2 (a, 0.5)).a * wobble;
    float i = clamp (floor (a * n), 0.0, n - 1.0);
    for (float k = max (0.0, i - 1.0); k <= min (n - 1.0, i + 1.0); k += 1.0)
    {
        vec4 s = texelFetch (spokes, ivec2 (int (k), 0), 0);
        float level = s[channel];
        float angle = (k + 0.5) / n * PI;
        vec2 dir = vec2 (p.x < 0.0 ? -sin (angle) : sin (angle), -cos (angle));
        float along = dot (p, dir), across = abs (dot (p, vec2 (-dir.y, dir.x)));
        float r0 = radius + s.a * wobble + 5.0 * scale;
        float outer = r0 + pow (level, 1.6) * reach;
        float inner = r0 - 10.0 * scale - level * level * reach * 0.22;
        float halfWidth = max (0.55 * scale, radius * PI / n * 0.24);

        float d = length (vec2 (across, max (max (r0 - along, along - outer), 0.0)));
        float shape = 1.0 - smoothstep (halfWidth - 0.5, halfWidth + 0.7, d);
        float travel = clamp ((along - r0) / max (outer - r0, 1.0), 0.0, 1.0);
        vec3 colour = pal ((k + 0.5) / n);
        light += colour * shape * (0.10 + level * (0.35 + 0.95 * travel) + 1.3 * s.b * travel);

        d = length (vec2 (across, max (max (inner - along, along - (r0 - 10.0 * scale)), 0.0)));
        light += colour * (1.0 - smoothstep (halfWidth - 0.5, halfWidth + 0.7, d)) * 0.22 * level;
    }

    vec3 ringColour = pal (a);
    light += ringColour * exp (-sq ((r - ring) / (0.9 * scale))) * (0.22 + 0.5 * idle);

    for (int k = 0; k < 10; ++k)
        if (ripples[k].y > 0.0)
            light += pal (ripples[k].z) * ripples[k].y * exp (-sq ((r - ripples[k].x) / ripples[k].w));

    frag = vec4 (light, 1.0);
}
)");
        }

        void release() override   { lines.release(); shader.release(); spokes.release(); }

        void render (const Frame& f, Target& out) override
        {
            const auto unit = (float) juce::jmin (f.width, f.height);
            const auto bass = juce::jmax (f.signal.fast[Sub], f.signal.fast[Bass]);
            const auto radius = unit * (0.15f + 0.18f * f.variation) * (1.0f + 0.10f * f.settings.intensity * (bass * bass + f.signal.pulse[Sub] * 0.5f));

            scope.update (f, f.signal.fast[Sub] > f.signal.fast[Bass] ? Sub : Bass, 0.045, kSpokes);

            std::array<float, kSpokes * 4> data;
            for (int i = 0; i < kSpokes; ++i)
            {
                const auto k = (size_t) i;
                const auto a = k * 2, b = k * 2 + 1;
                data[k * 4]     = juce::jmax (f.signal.specL[a], f.signal.specL[b]);
                data[k * 4 + 1] = juce::jmax (f.signal.specR[a], f.signal.specR[b]);
                data[k * 4 + 2] = juce::jmax (f.signal.flux[a], f.signal.flux[b]);
                data[k * 4 + 3] = scope.wave[k] * std::sin (((float) i + 0.5f) / kSpokes * juce::MathConstants<float>::pi);
            }
            spokes.upload (kSpokes, 1, GL_RGBA32F, GL_RGBA, data.data());

            // Each detected onset launches a ripple; low ones are wide and slow, high ones thin and quick.
            for (size_t b = 0; b < (size_t) kBands; ++b)
                if (f.onset[b] > 0.12f)
                {
                    auto& r = *std::min_element (ripples.begin(), ripples.end(), [] (auto& x, auto& y) { return x.light < y.light; });
                    r = { radius, f.onset[b] * f.onset[b] * (0.62f - 0.07f * (float) b), (int) b };
                }

            std::array<float, kRipples * 4> packed {};
            for (size_t i = 0; i < ripples.size(); ++i)
            {
                auto& r = ripples[i];
                const auto b = (float) r.band;
                r.radius += f.dt * unit * (0.55f + 0.08f * b);
                r.light *= std::exp (-f.dt * (4.6f + 1.2f * b));
                if (r.light < 0.004f) r.light = 0.0f;
                packed[i * 4] = r.radius;
                packed[i * 4 + 1] = r.light * 0.5f * f.settings.intensity;
                packed[i * 4 + 2] = b / (float) (kBands - 1);
                packed[i * 4 + 3] = f.scale * (3.4f - 0.42f * b);
            }

            out.bind();
            shader.use();
            shader.texture ("palette", 0, f.palette);
            shader.texture ("spokes", 1, spokes.tex);
            shader.set ("size", (float) f.width, (float) f.height);
            shader.set ("scale", f.scale);
            shader.set ("radius", radius);
            shader.set ("reach", (unit * 0.56f - radius) * juce::jmin (1.25f, f.settings.intensity));
            shader.set ("wobble", radius * 0.12f * bass * f.settings.intensity);
            shader.set ("idle", bass);
            shader.setArray4 ("ripples", packed.data(), kRipples);
            drawFullscreen();

            // Core: the same beam as the Beam mode, on the last 40 ms.
            auto recent = f;
            recent.previous = f.position - f.sampleRate * 0.040;
            tracer.trace (recent, { (float) f.width * 0.5f, (float) f.height * 0.5f }, { radius * 0.72f, radius * 0.72f }, 0.4f, 1.1e5f * f.scale * f.scale);
            lines.draw (tracer.getPoints(), 0.85f * f.scale, f.width, f.height, f.palette);
        }

    private:
        struct Ripple { float radius = 0.0f, light = 0.0f; int band = 0; };
        std::array<Ripple, kRipples> ripples;
        Shader shader;
        DataTexture spokes;
        BandScope scope;
        BeamTracer tracer;
        LineRenderer lines;
    };
}

std::unique_ptr<Mode> createHalo() { return std::make_unique<Halo>(); }

} // namespace prisme::gfx
