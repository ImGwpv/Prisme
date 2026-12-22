#include "Tracing.h"

namespace prisme::gfx
{

namespace
{
    class Beam final : public Mode
    {
    public:
        bool init() override
        {
            return lines.init() && copy.build ("beam copy", fullscreenVertex, R"(
in vec2 uv; out vec4 frag; uniform sampler2D src;
void main() { frag = vec4 (texture (src, uv).rgb, 1.0); }
)") && fade.build ("beam fade", fullscreenVertex, "out vec4 frag; uniform float k; void main() { frag = vec4 (0.0, 0.0, 0.0, k); }");
        }

        void release() override
        {
            lines.release();
            copy.release();
            fade.release();
            phosphor.release();
        }

        void render (const Frame& f, Target& out) override
        {
            phosphor.ensure (f.width, f.height, GL_RGBA16F, GL_LINEAR, true);
            phosphor.bind();

            // Phosphor: exponential decay in real time, whatever the frame rate.
            const auto persistence = 0.012f + 0.40f * f.settings.trail * f.settings.trail * f.settings.trail;
            glEnable (GL_BLEND);
            glBlendFunc (GL_ZERO, GL_SRC_ALPHA);
            fade.use();
            fade.set ("k", std::exp (-f.dt / persistence));
            drawFullscreen();
            glDisable (GL_BLEND);

            const auto w = (float) f.width, h = (float) f.height;
            const auto energy = 1.5e5f * f.scale * (h / (540.0f * f.scale)) * std::pow (0.06f / persistence, 0.65f);
            tracer.trace (f, { w * 0.5f, h * 0.5f }, { w * 0.43f, h * 0.43f }, f.variation, energy * f.scale);
            lines.draw (tracer.getPoints(), 0.95f * f.scale, f.width, f.height, f.palette);

            out.bind();
            copy.use();
            copy.texture ("src", 0, phosphor.tex);
            drawFullscreen();
        }

    private:
        BeamTracer tracer;
        LineRenderer lines;
        Shader copy, fade;
        Target phosphor;
    };
}

std::unique_ptr<Mode> createBeam() { return std::make_unique<Beam>(); }

} // namespace prisme::gfx
