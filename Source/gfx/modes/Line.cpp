#include "../Mode.h"

namespace prisme::gfx
{

namespace
{
    class Line final : public Mode
    {
    public:
        bool init() override
        {
            return shader.build ("line mode", fullscreenVertex, R"(
in vec2 uv; out vec4 frag;
uniform sampler2D curve;             // left (above), right (below), flux
uniform vec2 size; uniform float scale, height, margin;
void main()
{
    vec2 p = gl_FragCoord.xy - vec2 (0.0, size.y * 0.5);
    float u = (p.x / size.x - margin) / (1.0 - 2.0 * margin);
    float edge = smoothstep (0.0, 0.16, u) * smoothstep (0.0, 0.16, 1.0 - u);
    vec2 px = vec2 (1.0 / (size.x * (1.0 - 2.0 * margin)), 0.0);
    int side = p.y >= 0.0 ? 0 : 1;
    vec4 c = texture (curve, vec2 (u, 0.5));
    float a = texture (curve, vec2 (u, 0.5) - px)[side], b = texture (curve, vec2 (u, 0.5) + px)[side];
    float h = c[side] * edge * height;
    float slope = (b - a) * 0.5 * edge * height;
    float d = abs (abs (p.y) - h) / sqrt (1.0 + slope * slope);
    float w = 0.62 * scale;
    float line = 1.0 - smoothstep (w - 0.5, w + 0.6, d);
    vec3 colour = pal (u);
    float reveal = smoothstep (0.0, 0.10, u) * smoothstep (0.0, 0.10, 1.0 - u);
    vec3 light = colour * line * (0.42 + 0.75 * c[side] + 0.9 * c.b) * reveal;
    light += colour * smoothstep (0.7, -0.7, abs (p.y) - h) * (0.004 + 0.022 * c[side]) * reveal;
    frag = vec4 (light, 1.0);
}
)");
        }

        void release() override   { shader.release(); curve.release(); }

        void render (const Frame& f, Target& out) override
        {
            // Gaussian smoothing across frequency, up to about an octave.
            const auto sigma = 2.0f + 14.0f * f.variation;
            const auto radius = (int) (sigma * 2.4f);
            std::vector<float>& k = kernel;
            k.resize ((size_t) (2 * radius + 1));
            float sum = 0.0f;
            for (int i = -radius; i <= radius; ++i)
                sum += k[(size_t) (i + radius)] = std::exp (-0.5f * (float) (i * i) / (sigma * sigma));

            const std::array<const std::array<float, kSpecBands>*, 3> source { &f.signal.specL, &f.signal.specR, &f.signal.flux };
            std::array<std::array<float, kSpecBands>, 3> smooth;
            for (size_t c = 0; c < 3; ++c)
                for (int i = 0; i < kSpecBands; ++i)
                {
                    float v = 0.0f;
                    for (int j = -radius; j <= radius; ++j)
                        if (i + j >= 0 && i + j < kSpecBands)
                        {
                            const auto x = (*source[c])[(size_t) (i + j)];
                            v += k[(size_t) (j + radius)] * x * x;
                        }
                    smooth[c][(size_t) i] = v / sum;
                }

            const auto n = f.width;
            data.assign ((size_t) n * 4, 0.0f);
            for (size_t c = 0; c < 3; ++c)
                resampleSpectrum (smooth[c], data.data() + c, n, 4);
            curve.upload (n, 1, GL_RGBA32F, GL_RGBA, data.data());

            out.bind();
            shader.use();
            shader.texture ("palette", 0, f.palette);
            shader.texture ("curve", 1, curve.tex);
            shader.set ("size", (float) n, (float) f.height);
            shader.set ("scale", f.scale);
            shader.set ("height", (float) f.height * 0.36f * f.settings.intensity);
            shader.set ("margin", 0.07f);
            drawFullscreen();
        }

    private:
        Shader shader;
        DataTexture curve;
        std::vector<float> data, kernel;
    };
}

std::unique_ptr<Mode> createLine() { return std::make_unique<Line>(); }

} // namespace prisme::gfx
