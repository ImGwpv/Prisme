#include "../Mode.h"

namespace prisme::gfx
{

namespace
{
    constexpr int kRows = 110;            // plus one live row in front
    constexpr int kColumns = 420;
    constexpr double kRowSeconds = 1.0 / 32.0;

    class Terrain final : public Mode
    {
    public:
        bool init() override
        {
            heights.assign ((size_t) ((kRows + 1) * kSpecBands * 2), 0.0f);
            glGenVertexArrays (1, &vao);
            return shader.build ("terrain", R"(
uniform sampler2D heights;           // one row per instant, ring buffer; last row is live. r level, g flux
uniform vec2 size;
uniform float head, slide, relief, tilt, scale;
out float v;                         // height above the ridge, pixels (negative below)
out float slope, depth, level, fresh, u;
const float N = 110.0;
vec2 at (float x, float row)
{
    float p = clamp (x, 0.0, 1.0) * 240.0 - 0.5;
    int i = int (floor (p));
    float t = p - float (i);
    t = t * t * (3.0 - 2.0 * t);
    return mix (texelFetch (heights, ivec2 (clamp (i, 0, 239), int (row)), 0).rg,
                texelFetch (heights, ivec2 (clamp (i + 1, 0, 239), int (row)), 0).rg, t);
}
void main()
{
    u = float (gl_VertexID >> 1) / 419.0;
    bool live = gl_InstanceID == int (N);
    float age = live ? 0.0 : N - 1.0 - float (gl_InstanceID);
    float row = live ? N : mod (head - age + N, N);
    depth = live ? 0.0 : (age + slide) / N;

    float s = 1.0 / (1.0 + depth * 2.3);
    float horizon = mix (0.18, 0.86, tilt);
    float ground = horizon - (horizon + 0.90) * s;
    float edge = smoothstep (0.0, 0.05, u) * smoothstep (0.0, 0.05, 1.0 - u);
    vec2 h = at (u, row) * edge;
    float du = 1.0 / 419.0;
    float lift = relief * s * size.y * 0.5;
    float y1 = at (u + du, row).r, y0 = at (u - du, row).r;
    slope = (y1 * y1 - y0 * y0) * edge * lift / (2.0 * du * 1.18 * s * size.x);
    level = h.r;
    fresh = h.g;

    float ridge = (ground * 0.5 + 0.5) * size.y + h.r * h.r * lift;
    float top = ridge + 3.0 * scale * sqrt (1.0 + slope * slope);
    float bottom = (ground * 0.5 + 0.5) * size.y - 3.0 * scale;
    float y = (gl_VertexID & 1) == 0 ? bottom : top;
    v = y - ridge;
    gl_Position = vec4 ((u * 2.0 - 1.0) * 1.18 * s, y / size.y * 2.0 - 1.0, 0.0, 1.0);
}
)", R"(
in float v; in float slope; in float depth; in float level; in float fresh; in float u;
out vec4 frag;
uniform float scale;
void main()
{
    float d = abs (v) / sqrt (1.0 + slope * slope);
    float w = scale * mix (0.85, 0.45, depth);
    float line = 1.0 - smoothstep (w - 0.55, w + 0.65, d);
    float body = smoothstep (0.8, -0.8, v);
    float haze = pow (1.0 - depth, 1.7);
    float edge = smoothstep (0.0, 0.04, u) * smoothstep (0.0, 0.04, 1.0 - u);
    vec3 c = pal (u);
    vec3 light = c * line * (0.05 + 1.28 * level + 1.1 * fresh * (1.0 - depth)) * haze * edge;
    light += c * body * level * level * 0.055 * haze * exp (v / (26.0 * scale));
    frag = vec4 (light, max (body, line));
}
)");
        }

        void release() override
        {
            shader.release();
            texture.release();
            if (vao != 0) glDeleteVertexArrays (1, &vao);
            vao = 0;
        }

        void render (const Frame& f, Target& out) override
        {
            // The loudest value of each band since the previous row: brief hits are never skipped.
            for (size_t i = 0; i < (size_t) kSpecBands; ++i)
            {
                pending[i * 2] = juce::jmax (pending[i * 2], f.signal.spec[i]);
                pending[i * 2 + 1] = juce::jmax (pending[i * 2 + 1], f.signal.flux[i]);
            }

            elapsed += f.dt;
            while (elapsed >= kRowSeconds)
            {
                elapsed -= kRowSeconds;
                head = (head + 1) % kRows;
                std::copy (pending.begin(), pending.end(), heights.begin() + head * kSpecBands * 2);
                pending.fill (0.0f);
            }

            for (size_t i = 0; i < (size_t) kSpecBands; ++i)
            {
                heights[(size_t) (kRows * kSpecBands * 2) + i * 2] = f.signal.spec[i];
                heights[(size_t) (kRows * kSpecBands * 2) + i * 2 + 1] = f.signal.flux[i];
            }
            texture.upload (kSpecBands, kRows + 1, GL_RG16F, GL_RG, heights.data(), GL_NEAREST);

            out.bind();
            glEnable (GL_BLEND);
            glBlendFunc (GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            shader.use();
            shader.texture ("palette", 0, f.palette);
            shader.texture ("heights", 1, texture.tex);
            shader.set ("size", (float) f.width, (float) f.height);
            shader.set ("head", (float) head);
            shader.set ("slide", (float) (elapsed / kRowSeconds));
            shader.set ("relief", 1.35f * f.settings.intensity);
            shader.set ("tilt", f.variation);
            shader.set ("scale", f.scale);
            glBindVertexArray (vao);
            glDrawArraysInstanced (GL_TRIANGLE_STRIP, 0, kColumns * 2, kRows + 1);     // far to near
            glBindVertexArray (0);
            glDisable (GL_BLEND);
        }

    private:
        Shader shader;
        DataTexture texture;
        GLuint vao = 0;
        std::vector<float> heights;
        std::array<float, kSpecBands * 2> pending {};
        double elapsed = 0.0;
        int head = 0;
    };
}

std::unique_ptr<Mode> createTerrain() { return std::make_unique<Terrain>(); }

} // namespace prisme::gfx
