#include "../Mode.h"

namespace prisme::gfx
{

namespace
{
    // Vibration of a square plate (Chladni figures). The figure of each band is set by the
    // frequency actually dominating that band: higher notes fold the plate more finely.
    const char* const plate = R"(
uniform vec2 waves[6];
uniform float weights[6];
uniform float layers;
const float PI = 3.14159265;
// Returns displacement and its gradient at p, as felt by grains of a given group.
vec3 plateAt (vec2 p, int group)
{
    vec3 r = vec3 (0.0);
    float total = 1e-4;
    for (int b = 0; b < 6; ++b)
    {
        float w = weights[b] * mix (1.0, (b < 3) == (group == 0) ? 1.0 : 0.0, layers);
        vec2 k = waves[b] * PI;
        float s = (b & 1) == 0 ? -1.0 : 1.0;
        vec2 cx = cos (k * p.x), cy = cos (k * p.y), sx = sin (k * p.x), sy = sin (k * p.y);
        r.x += w * (cx.x * cy.y + s * cx.y * cy.x);
        r.y += w * (-k.x * sx.x * cy.y - s * k.y * sx.y * cy.x);
        r.z += w * (-k.y * cx.x * sy.y - s * k.x * cx.y * sy.x);
        total += w;
    }
    return r / total;
}
uint hash (uint x) { x = x * 747796405u + 2891336453u; x = ((x >> ((x >> 28u) + 4u)) ^ x) * 277803737u; return (x >> 22u) ^ x; }
float rnd (inout uint s) { s = hash (s); return float (s) / 4294967295.0; }
)";

    class Cymatics final : public Mode
    {
    public:
        bool init() override
        {
            needsSeed = true;
            glGenVertexArrays (1, &vao);

            const auto sim = std::string (plate) + R"(
out vec4 frag;
uniform sampler2D state;
uniform float dt, drive, seedValue, aspect, reset;
uniform vec2 bursts;                 // low, high onsets
void main()
{
    ivec2 cell = ivec2 (gl_FragCoord.xy);
    uint seed = hash (uint (cell.x) + uint (cell.y) * 4096u + uint (seedValue) * 7919u);
    vec4 s = texelFetch (state, cell, 0);
    int group = (cell.x + cell.y) & 1;
    vec2 limit = vec2 (aspect, 1.0) * 1.03;

    if (reset > 0.5 || rnd (seed) < dt * 0.22 * drive || any (greaterThan (abs (s.xy), limit)))
        s = vec4 ((vec2 (rnd (seed), rnd (seed)) * 2.0 - 1.0) * limit, 0.0, 0.0);

    vec3 w = plateAt (s.xy, group);
    vec2 slope = w.yz;
    // Grains slide towards the nearest still line and are shaken where the plate moves.
    vec2 toLine = -w.x * slope / (dot (slope, slope) + 1.5);
    toLine *= min (1.0, 0.12 / (length (toLine) + 1e-5));
    float shake = abs (w.x);
    float angle = rnd (seed) * 2.0 * PI;
    vec2 jump = vec2 (cos (angle), sin (angle)) * sqrt (rnd (seed));
    float burst = group == 0 ? bursts.x : bursts.y;
    vec2 wanted = toLine * 9.0 * drive + jump * (0.05 * drive + shake * (0.9 * drive + 4.5 * burst));
    s.zw = mix (s.zw, wanted, 1.0 - exp (-dt * 22.0));
    s.xy += s.zw * dt;
    frag = s;
}
)";
            const auto vertex = std::string (plate) + R"(
uniform sampler2D state;
uniform float aspect, pointSize, light, spread;
out float brightness;
out float tint;
void main()
{
    int w = textureSize (state, 0).x;
    ivec2 cell = ivec2 (gl_VertexID % w, gl_VertexID / w);
    vec4 s = texelFetch (state, cell, 0);
    int group = (cell.x + cell.y) & 1;
    uint seed = hash (uint (gl_VertexID));
    float speed = length (s.zw);
    float still = 1.0 - clamp (abs (plateAt (s.xy, group).x) * 1.6, 0.0, 1.0);
    tint = (group == 0 ? 0.0 : 0.58) + 0.42 * clamp (speed * 1.6 + rnd (seed) * 0.35, 0.0, 1.0);
    brightness = light * (0.35 + 0.65 * still + speed * 0.9) * (0.5 + rnd (seed));
    gl_PointSize = pointSize * (group == 0 ? 1.25 : 0.9);
    gl_Position = vec4 (s.x / aspect, s.y, 0.0, 1.0);
}
)";
            return simulate.build ("cymatics sim", fullscreenVertex, sim.c_str())
                && draw.build ("cymatics draw", vertex.c_str(), R"(
in float brightness; in float tint; out vec4 frag;
void main()
{
    float d = length (gl_PointCoord - 0.5) * 2.0;
    frag = vec4 (pal (tint) * brightness * (1.0 - smoothstep (0.35, 1.0, d)), 0.0);
}
)");
        }

        void release() override
        {
            simulate.release();
            draw.release();
            state.release();
            if (vao != 0) glDeleteVertexArrays (1, &vao);
            vao = 0;
        }

        void render (const Frame& f, Target& out) override
        {
            const auto cols = f.settings.highQuality ? 560 : 320, rows = f.settings.highQuality ? 360 : 224;
            if (state.ensure (cols, rows, GL_RGBA32F, GL_NEAREST))
                needsSeed = true;

            // Plate frequencies: dispersion makes the wavenumber grow slower than the frequency.
            static constexpr std::array<float, kBands> angles { 0.46f, 1.02f, 0.38f, 0.93f, 0.31f, 1.12f };
            std::array<float, kBands * 2> waves;
            std::array<float, kBands> weights;
            float drive = 0.0f;
            for (size_t b = 0; b < (size_t) kBands; ++b)
            {
                const auto k = 1.35f * std::pow (f.analysis.v.peakHz[b] / 40.0f, 0.34f);
                waveNumber[b] += (k - waveNumber[b]) * (1.0f - std::exp (-f.dt * 9.0f));
                waves[b * 2] = waveNumber[b] * std::cos (angles[b]);
                waves[b * 2 + 1] = waveNumber[b] * std::sin (angles[b]);
                const auto level = f.signal.band[b];
                // The figure follows the music's balance, not each hit: sand needs time to settle.
                const auto target = level * level * (1.0f - 0.11f * (float) b);
                weight[b] += (target - weight[b]) * (1.0f - std::exp (-f.dt * (target > weight[b] ? 7.0f : 1.6f)));
                weights[b] = weight[b];
                drive = juce::jmax (drive, level);
            }
            drive *= drive;

            if (f.dt > 0.0f || needsSeed)
            {
                state.b.bind();
                simulate.use();
                simulate.texture ("state", 0, state.a.tex);
                simulate.setArray2 ("waves", waves.data(), kBands);
                simulate.setArray ("weights", weights.data(), kBands);
                simulate.set ("layers", f.variation);
                simulate.set ("dt", juce::jmin (f.dt, 1.0f / 25.0f));
                simulate.set ("drive", drive * juce::jmin (2.0f, 0.3f + 0.7f * f.settings.intensity));
                simulate.set ("bursts", f.signal.pulse[Sub] * f.settings.intensity, juce::jmax (f.signal.pulse[HighMid], f.signal.pulse[High]) * 0.6f * f.settings.intensity);
                simulate.set ("aspect", (float) f.width / (float) f.height);
                simulate.set ("seedValue", (float) (++step % 100000));
                simulate.set ("reset", needsSeed ? 1.0f : 0.0f);
                drawFullscreen();
                state.swap();
                needsSeed = false;
            }

            out.bind();
            glEnable (GL_PROGRAM_POINT_SIZE);
            glEnable (GL_BLEND);
            glBlendFunc (GL_ONE, GL_ONE);
            draw.use();
            draw.texture ("palette", 0, f.palette);
            draw.texture ("state", 1, state.a.tex);
            draw.setArray2 ("waves", waves.data(), kBands);
            draw.setArray ("weights", weights.data(), kBands);
            draw.set ("layers", f.variation);
            draw.set ("aspect", (float) f.width / (float) f.height);
            const auto size = juce::jmax (1.4f, 1.45f * f.scale * std::sqrt ((float) f.height / (540.0f * f.scale)));
            draw.set ("pointSize", size);
            draw.set ("light", (0.012f + 0.50f * drive) * (f.settings.highQuality ? 0.55f : 1.1f));
            glBindVertexArray (vao);
            glDrawArrays (GL_POINTS, 0, cols * rows);
            glBindVertexArray (0);
            glDisable (GL_BLEND);
            glDisable (GL_PROGRAM_POINT_SIZE);
        }

    private:
        Shader simulate, draw;
        PingPong state;
        GLuint vao = 0;
        std::array<float, kBands> weight {};
        std::array<float, kBands> waveNumber { 1.6f, 2.4f, 3.6f, 5.6f, 9.2f, 14.0f };
        int step = 0;
        bool needsSeed = true;
    };
}

std::unique_ptr<Mode> createCymatics() { return std::make_unique<Cymatics>(); }

} // namespace prisme::gfx
