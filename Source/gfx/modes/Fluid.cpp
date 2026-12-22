#include "../Mode.h"

namespace prisme::gfx
{

namespace
{
    /** Incompressible fluid (stable fluids with vorticity confinement), solved on the GPU.
        Nothing moves by itself: all momentum and all dye come from the six bands. */
    class Fluid final : public Mode
    {
    public:
        bool init() override
        {
            const auto fs = [] (Shader& s, const char* name, const char* code) { return s.build (name, fullscreenVertex, code); };

            return fs (advect, "fluid advect", R"(
in vec2 uv; out vec4 frag;
uniform sampler2D velocity, field; uniform vec2 texel; uniform float dt, keep;
void main() { frag = texture (field, uv - dt * texture (velocity, uv).xy * texel) * keep; }
)")
                && fs (force, "fluid force", R"(
in vec2 uv; out vec4 frag;
uniform sampler2D velocity; uniform vec2 texel; uniform float dt, swirl, aspect;
uniform vec4 emitters[6];            // position, radius, radial push
uniform vec2 jets[6];
float curlAt (vec2 p)
{
    return texture (velocity, p + vec2 (texel.x, 0.0)).y - texture (velocity, p - vec2 (texel.x, 0.0)).y
         - texture (velocity, p + vec2 (0.0, texel.y)).x + texture (velocity, p - vec2 (0.0, texel.y)).x;
}
void main()
{
    vec2 v = texture (velocity, uv).xy;
    float c = curlAt (uv);
    vec2 g = vec2 (abs (curlAt (uv + vec2 (0.0, texel.y))) - abs (curlAt (uv - vec2 (0.0, texel.y))),
                   abs (curlAt (uv - vec2 (texel.x, 0.0))) - abs (curlAt (uv + vec2 (texel.x, 0.0))));
    v += g / (length (g) + 1e-3) * c * swirl * dt;

    for (int i = 0; i < 6; ++i)
    {
        vec2 d = (uv - emitters[i].xy) * vec2 (aspect, 1.0);
        float w = exp (-dot (d, d) / sq (emitters[i].z));
        v += w * (jets[i] + normalize (d + 1e-5) * emitters[i].w) * dt;
    }
    // Soft walls.
    vec2 edge = smoothstep (vec2 (0.0), vec2 (0.05), uv) * smoothstep (vec2 (0.0), vec2 (0.05), 1.0 - uv);
    frag = vec4 (v * edge.x * edge.y, 0.0, 1.0);
}
)")
                && fs (divergence, "fluid divergence", R"(
in vec2 uv; out vec4 frag; uniform sampler2D velocity; uniform vec2 texel;
void main()
{
    float l = texture (velocity, uv - vec2 (texel.x, 0.0)).x, r = texture (velocity, uv + vec2 (texel.x, 0.0)).x;
    float b = texture (velocity, uv - vec2 (0.0, texel.y)).y, t = texture (velocity, uv + vec2 (0.0, texel.y)).y;
    frag = vec4 (0.5 * (r - l + t - b), 0.0, 0.0, 1.0);
}
)")
                && fs (jacobi, "fluid pressure", R"(
in vec2 uv; out vec4 frag; uniform sampler2D pressure, source; uniform vec2 texel;
void main()
{
    float s = texture (pressure, uv - vec2 (texel.x, 0.0)).r + texture (pressure, uv + vec2 (texel.x, 0.0)).r
            + texture (pressure, uv - vec2 (0.0, texel.y)).r + texture (pressure, uv + vec2 (0.0, texel.y)).r;
    frag = vec4 ((s - texture (source, uv).r) * 0.25, 0.0, 0.0, 1.0);
}
)")
                && fs (project, "fluid project", R"(
in vec2 uv; out vec4 frag; uniform sampler2D pressure, velocity; uniform vec2 texel;
void main()
{
    vec2 g = vec2 (texture (pressure, uv + vec2 (texel.x, 0.0)).r - texture (pressure, uv - vec2 (texel.x, 0.0)).r,
                   texture (pressure, uv + vec2 (0.0, texel.y)).r - texture (pressure, uv - vec2 (0.0, texel.y)).r);
    frag = vec4 (texture (velocity, uv).xy - 0.5 * g, 0.0, 1.0);
}
)")
                && fs (dyeSource, "fluid dye", R"(
in vec2 uv; out vec4 frag; uniform float aspect;
uniform vec4 emitters[6]; uniform float amounts[6];
void main()
{
    vec3 c = vec3 (0.0);
    for (int i = 0; i < 6; ++i)
    {
        vec2 d = (uv - emitters[i].xy) * vec2 (aspect, 1.0);
        c += pal (float (i) / 5.0) * amounts[i] * exp (-dot (d, d) / sq (emitters[i].z * 0.62));
    }
    frag = vec4 (c, 1.0);
}
)")
                && fs (display, "fluid display", R"(
in vec2 uv; out vec4 frag; uniform sampler2D dye; uniform vec2 texel;
float lum (vec2 p) { return dot (texture (dye, p).rgb, vec3 (0.3, 0.5, 0.2)); }
void main()
{
    vec3 c = texture (dye, uv).rgb;
    vec2 g = vec2 (lum (uv + vec2 (texel.x, 0.0)) - lum (uv - vec2 (texel.x, 0.0)),
                   lum (uv + vec2 (0.0, texel.y)) - lum (uv - vec2 (0.0, texel.y)));
    // Fronts between dye and empty fluid catch the light; the body stays translucent.
    float l = dot (c, vec3 (0.3, 0.5, 0.2));
    float rim = clamp (length (g) / (l + 0.04) * 3.2, 0.0, 1.6);
    float side = 1.0 + 0.45 * dot (normalize (g + 1e-5), vec2 (-0.5, 0.86)) * min (1.0, rim);
    frag = vec4 (c * (0.55 + 0.9 * rim) * side, 1.0);
}
)");
        }

        void release() override
        {
            for (auto* s : { &advect, &force, &divergence, &jacobi, &project, &dyeSource, &display })
                s->release();
            velocity.release();
            pressure.release();
            dye.release();
            div.release();
        }

        void render (const Frame& f, Target& out) override
        {
            const auto aspect = (float) f.width / (float) f.height;
            const auto rows = f.settings.highQuality ? 256 : 160;
            const auto cols = juce::roundToInt ((float) rows * aspect);
            const auto dyeRows = juce::jmin (f.height, f.settings.highQuality ? 900 : 540);
            velocity.ensure (cols, rows, GL_RG16F, GL_LINEAR, true);
            pressure.ensure (cols, rows, GL_R16F);
            div.ensure (cols, rows, GL_R16F);
            dye.ensure (juce::roundToInt ((float) dyeRows * aspect), dyeRows, GL_RGBA16F, GL_LINEAR, true);

            if (f.dt > 0.0f)
                simulate (f, aspect, (float) rows);

            out.bind();
            display.use();
            display.texture ("dye", 0, dye.a.tex);
            display.set ("texel", 1.0f / (float) dye.a.width, 1.0f / (float) dye.a.height);
            drawFullscreen();
        }

    private:
        void simulate (const Frame& f, float aspect, float rows)
        {
            const auto dt = juce::jmin (f.dt, 1.0f / 30.0f);
            const auto tx = 1.0f / (float) velocity.a.width, ty = 1.0f / (float) velocity.a.height;
            const auto power = f.settings.intensity;

            std::array<float, 4 * kBands> emitters;
            std::array<float, 2 * kBands> jets;
            std::array<float, kBands> amounts;
            for (size_t b = 0; b < (size_t) kBands; ++b)
            {
                const auto k = (float) b;
                const auto level = f.signal.fast[b], hit = f.signal.pulse[b];
                // Where a band sits on its arc is its dominant pitch; left-right is its stereo position.
                const auto pitch = std::log2 (f.analysis.v.peakHz[b] / kBandCentre[b]);
                angle[b] += (0.9f * pitch - angle[b]) * (1.0f - std::exp (-dt * 7.0f));
                const auto a = juce::MathConstants<float>::twoPi * (k * 0.381966f) + 1.57f + angle[b];
                const auto distance = b == 0 ? 0.0f : 0.085f + 0.040f * k;
                const auto c = std::cos (a), s = std::sin (a);

                emitters[b * 4]     = 0.5f + (c * distance * 1.45f + f.analysis.v.pan[b] * 0.22f) / aspect;
                emitters[b * 4 + 1] = 0.5f + s * distance;
                emitters[b * 4 + 2] = 0.095f - 0.0135f * k;
                emitters[b * 4 + 3] = rows * power * (b == 0 ? 12.0f * hit + 1.5f * level * level : 2.6f * hit);
                const auto jet = rows * power * (b == 0 ? 0.0f : level * level * (4.2f + 0.9f * k) + hit * (4.0f + 1.6f * k));
                const auto turn = 0.55f * ((b & 1) == 0 ? 1.0f : -1.0f);
                jets[b * 2]     = jet * (c * std::cos (turn) - s * std::sin (turn));
                jets[b * 2 + 1] = jet * (s * std::cos (turn) + c * std::sin (turn));
                amounts[b] = dt * (level * level * 5.0f + hit * hit * 16.0f) * (b == 0 ? 1.0f : 0.9f + 0.28f * k);
            }

            glDisable (GL_BLEND);
            velocity.b.bind();
            force.use();
            force.texture ("velocity", 0, velocity.a.tex);
            force.set ("texel", tx, ty);
            force.set ("dt", dt);
            force.set ("swirl", f.variation * 20.0f);
            force.set ("aspect", aspect);
            force.setArray4 ("emitters", emitters.data(), kBands);
            force.setArray2 ("jets", jets.data(), kBands);
            drawFullscreen();
            velocity.swap();

            div.bind();
            divergence.use();
            divergence.texture ("velocity", 0, velocity.a.tex);
            divergence.set ("texel", tx, ty);
            drawFullscreen();

            jacobi.use();
            jacobi.set ("texel", tx, ty);
            jacobi.texture ("source", 1, div.tex);
            for (int i = 0; i < (f.settings.highQuality ? 26 : 18); ++i)       // warm start from the previous image
            {
                pressure.b.bind();
                jacobi.texture ("pressure", 0, pressure.a.tex);
                drawFullscreen();
                pressure.swap();
            }

            velocity.b.bind();
            project.use();
            project.texture ("pressure", 0, pressure.a.tex);
            project.texture ("velocity", 1, velocity.a.tex);
            project.set ("texel", tx, ty);
            drawFullscreen();
            velocity.swap();

            velocity.b.bind();
            advect.use();
            advect.set ("texel", tx, ty);
            advect.set ("dt", dt);
            advect.set ("keep", std::exp (-dt * 0.9f));
            advect.texture ("velocity", 0, velocity.a.tex);
            advect.texture ("field", 1, velocity.a.tex);
            drawFullscreen();
            velocity.swap();

            dye.b.bind();
            advect.set ("keep", std::exp (-dt * (3.4f - 3.0f * f.settings.trail)));
            advect.texture ("velocity", 0, velocity.a.tex);
            advect.texture ("field", 1, dye.a.tex);
            drawFullscreen();

            glEnable (GL_BLEND);
            glBlendFunc (GL_ONE, GL_ONE);
            dyeSource.use();
            dyeSource.texture ("palette", 0, f.palette);
            dyeSource.set ("aspect", aspect);
            dyeSource.setArray4 ("emitters", emitters.data(), kBands);
            dyeSource.setArray ("amounts", amounts.data(), kBands);
            drawFullscreen();
            glDisable (GL_BLEND);
            dye.swap();
        }

        Shader advect, force, divergence, jacobi, project, dyeSource, display;
        PingPong velocity, pressure, dye;
        Target div;
        std::array<float, kBands> angle {};
    };
}

std::unique_ptr<Mode> createFluid() { return std::make_unique<Fluid>(); }

} // namespace prisme::gfx
