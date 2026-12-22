#include "Tracing.h"

namespace prisme::gfx
{

namespace
{
    constexpr auto pi = juce::MathConstants<float>::pi;

    /** Circles the beam and, at random moments, leaves for another point of view.

        Departures wait for a bass hit so that they fall on the music. The camera hangs from
        critically damped springs: a new destination bends the current movement, never cuts it. */
    class OrbitCamera
    {
    public:
        void update (const Frame& f, float orbit)
        {
            const auto dt = f.dt;
            if (dt <= 0.0f)
                return;

            if (orbit < 0.005f)
            {
                yaw.target = 2.0f * pi * std::round (yaw.value / (2.0f * pi));
                pitch.target = 0.0f;
                roll.target = homeRoll;
                distance.target = homeDistance;
                countdown = 1.0f;
            }
            else
            {
                countdown -= dt * (0.4f + 1.2f * orbit);
                const auto hit = juce::jmax (f.onset[Sub], f.onset[Bass]);
                if ((countdown < 0.0f && hit > 0.15f) || countdown < -2.5f)
                    chooseView();

                yaw.target += direction * dt * orbit * (0.35f + 0.75f * f.signal.loudness);
                distance.velocity -= 0.9f * hit * orbit;          // leans in on each kick
            }

            // Between two views the camera takes its time; at full orbit it travels twice as fast.
            const auto speed = 1.7f + 1.7f * orbit;
            for (auto* s : { &yaw, &pitch, &roll })
                s->step (dt, speed);
            distance.step (dt, speed * 1.6f);
        }

        /** Rows of roll * pitch * yaw, one per screen axis; the third points at the viewer. */
        void prepare()
        {
            const auto cy = std::cos (yaw.value), sy = std::sin (yaw.value);
            const auto cp = std::cos (pitch.value), sp = std::sin (pitch.value);
            const auto cr = std::cos (roll.value), sr = std::sin (roll.value);
            const std::array<float, 3> x { cy, 0.0f, sy }, y { sp * sy, cp, -sp * cy };
            for (size_t i = 0; i < 3; ++i)
            {
                axes[0][i] = cr * x[i] - sr * y[i];
                axes[1][i] = sr * x[i] + cr * y[i];
            }
            axes[2] = { -cp * sy, sp, cp * cy };
        }

        /** Widens the shot when the newest part of the beam would leave the picture. halfWidth and
            halfHeight are the edges of the picture, in the units of the path. */
        void frame (const std::vector<BeamTracer::Sample>& path, float halfWidth, float halfHeight, float dt)
        {
            const auto d = effectiveDistance();
            float reach = 0.0f;
            for (size_t i = 0; i < path.size(); i += 4)
            {
                const auto& p = path[i];
                const auto on = [&p] (const std::array<float, 3>& a) { return a[0] * p.u + a[1] * p.v + a[2] * p.w; };
                const auto s = d / juce::jmax (0.35f, d - on (axes[2]));
                reach = juce::jmax (reach, s * juce::jmax (std::abs (on (axes[0])) / halfWidth, std::abs (on (axes[1])) / halfHeight));
            }
            // Opens within a few hundredths of a second, closes slowly: no pumping between two kicks.
            extent += (reach - extent) * (1.0f - std::exp (-dt / (reach > extent ? 0.05f : 2.5f)));
        }

        /** The beam looks short from its end, so the camera steps closer there. */
        float zoom() const
        {
            const auto wanted = 1.0f + 0.55f * axes[2][0] * axes[2][0];
            return juce::jmin (wanted, 0.88f / juce::jmax (0.05f, extent));
        }

        void apply (Shader& s) const
        {
            s.set ("axisX", axes[0][0], axes[0][1], axes[0][2]);
            s.set ("axisY", axes[1][0], axes[1][1], axes[1][2]);
            s.set ("axisZ", axes[2][0], axes[2][1], axes[2][2]);
            s.set ("distance", effectiveDistance());
        }

    private:
        struct Spring
        {
            float value, target = value, velocity = 0.0f;
            void step (float dt, float omega)                      // exact solution, stable at any frame rate
            {
                const auto x = value - target, c = velocity + omega * x, e = std::exp (-omega * dt);
                value = target + (x + c * dt) * e;
                velocity = (velocity - omega * c * dt) * e;
            }
        };

        float effectiveDistance() const    { return juce::jmax (1.8f, distance.value); }
        float between (float a, float b)   { return a + (b - a) * random.nextFloat(); }

        void chooseView()
        {
            if (random.nextFloat() < 0.4f)
                direction = -direction;
            yaw.target += direction * between (0.8f, 2.4f);

            // Straight along the axis the beam is only a dot: fine in passing, not as a destination.
            const auto along = std::remainder (yaw.target - 0.5f * pi, pi);
            if (std::abs (along) < 0.6f)
                yaw.target += direction * 0.9f;

            pitch.target = between (-0.75f, 0.75f);
            roll.target = homeRoll + between (-0.75f, 0.45f);
            distance.target = between (1.9f, 3.1f);
            countdown = between (3.0f, 8.0f);
        }

        static constexpr float homeRoll = 0.62f, homeDistance = 2.6f;
        juce::Random random { juce::Random::getSystemRandom().nextInt64() };
        Spring yaw { 0.0f }, pitch { 0.0f }, roll { homeRoll }, distance { homeDistance };
        std::array<std::array<float, 3>, 3> axes {};
        float direction = 1.0f, countdown = 2.0f, extent = 0.0f;
    };

    /** The recent path of the beam is kept in space, not on screen, so the afterglow turns with
        the camera instead of smearing. */
    class Beam final : public Mode
    {
    public:
        bool init() override
        {
            glGenVertexArrays (1, &vao);
            glGenBuffers (1, &vbo);
            capacity = 0;

            return shader.build ("beam", R"(
layout (location = 0) in vec4 a;     // position in space, colour
layout (location = 1) in vec4 b;
uniform vec2 size;
uniform vec3 axisX, axisY, axisZ;
uniform float distance, unit, width, energy, age, stride, decay;
out vec2 local;
flat out float len;
flat out float brightness;
flat out float sigma;
out float tint;
float sq (float x) { return x * x; }
vec3 project (vec3 p)                // pixels, magnification
{
    float s = distance / max (0.35, distance - dot (axisZ, p));
    return vec3 (vec2 (dot (axisX, p), dot (axisY, p)) * unit * s + size * 0.5, s);
}
void main()
{
    vec3 p = project (a.xyz), q = project (b.xyz);
    vec2 d = q.xy - p.xy;
    len = length (d);
    vec2 dir = len > 1e-4 ? d / len : vec2 (1.0, 0.0);
    len = max (len, 0.04);

    // Near parts are larger and brighter, and the focus is on the centre.
    float s = 0.5 * (p.z + q.z), blur = sqrt (1.0 + 5.0 * sq (1.0 - 1.0 / s));
    sigma = width * s * blur;
    float fade = exp (-(age - float (gl_InstanceID) * stride) * decay);
    brightness = energy * stride * s * s / (blur * len) * max (0.0, fade - 0.01);

    float r = sigma * 3.2 + 0.7;
    vec2 corner = vec2 (gl_VertexID & 1, gl_VertexID >> 1);
    local = vec2 (mix (-r, len + r, corner.x), mix (-r, r, corner.y));
    tint = mix (a.w, b.w, corner.x);
    gl_Position = vec4 ((p.xy + dir * local.x + vec2 (-dir.y, dir.x) * local.y) / size * 2.0 - 1.0, 0.0, 1.0);
}
)", LineRenderer::fragment);
        }

        void release() override
        {
            shader.release();
            if (vao != 0) glDeleteVertexArrays (1, &vao);
            if (vbo != 0) glDeleteBuffers (1, &vbo);
            vao = vbo = 0;
        }

        void render (const Frame& f, Target& out) override
        {
            const auto w = (float) f.width, h = (float) f.height;
            const auto unit = juce::jmin (h * 0.50f, w * 0.40f);
            const auto& path = tracer.sample (f, f.variation, true);
            append (f, path);
            camera.update (f, f.settings.orbit);
            camera.prepare();
            camera.frame (path, 0.5f * w / unit, 0.5f * h / unit, f.dt);

            const auto persistence = persistenceFor (f.settings.trail);
            const auto rate = f.sampleRate * BeamTracer::oversampling (f.sampleRate);
            const auto wanted = juce::jmin (written, (int64_t) capacity - 8, (int64_t) (rate * persistence * 4.6));
            if (wanted < 2)
                return;

            const auto newest = written - 1;
            // Where the glow has become faint, fewer points are enough. Boundaries sit on multiples of
            // four, so the same segments are drawn from one image to the next.
            const auto fineSeconds = f.settings.highQuality ? 0.25f : 0.03f;
            const auto fineStart = juce::jmax ((int64_t) 0, newest - (int64_t) (rate * fineSeconds)) / 4 * 4;
            const auto oldest = juce::jmin (fineStart, (newest - wanted + 4) / 4 * 4);

            out.bind();
            shader.use();
            shader.set ("size", w, h);
            shader.set ("unit", unit * camera.zoom());
            shader.set ("width", 0.95f * f.scale);
            shader.set ("energy", 1.5e5f * f.scale * (h / 540.0f) * std::pow (0.06f / persistence, 0.65f) / (float) rate);
            shader.set ("decay", (float) (1.0 / (persistence * rate)));
            shader.texture ("palette", 0, f.palette);
            camera.apply (shader);

            glEnable (GL_BLEND);
            glBlendFunc (GL_ONE, GL_ONE);
            glBindVertexArray (vao);
            glBindBuffer (GL_ARRAY_BUFFER, vbo);
            draw (oldest, fineStart, f.settings.highQuality ? 2 : 4, newest);
            draw (fineStart, newest, 1, newest);
            glBindVertexArray (0);
            glBindBuffer (GL_ARRAY_BUFFER, 0);
            glDisable (GL_BLEND);
        }

    private:
        using Sample = BeamTracer::Sample;

        static float persistenceFor (float trail)   { return 0.012f + 0.40f * trail * trail * trail; }

        /** Adds the audio heard since the last image to the ring kept on the graphics card. */
        void append (const Frame& f, const std::vector<Sample>& path)
        {
            const auto rate = f.sampleRate * BeamTracer::oversampling (f.sampleRate);
            const auto needed = ((int) (rate * persistenceFor (1.0f) * 4.8) + 8) / 4 * 4;
            glBindBuffer (GL_ARRAY_BUFFER, vbo);
            if (needed != capacity)
            {
                capacity = needed;
                glBufferData (GL_ARRAY_BUFFER, (GLsizeiptr) ((size_t) (capacity + 1) * sizeof (Sample)), nullptr, GL_DYNAMIC_DRAW);
                written = 0;
            }
            if (std::abs (f.previous - lastPosition) > 1.0)          // the mode has just been opened, or audio was skipped
                written = 0;
            lastPosition = f.position;

            if (path.size() > 1)
            {
                // The first point repeats the last one of the previous image.
                const auto skip = written > 0 ? (size_t) 1 : (size_t) 0;
                const auto* data = path.data() + skip;
                auto left = juce::jmin ((int) (path.size() - skip), capacity);
                while (left > 0)
                {
                    const auto slot = (int) (written % capacity);
                    const auto count = juce::jmin (left, capacity - slot);
                    glBufferSubData (GL_ARRAY_BUFFER, (GLintptr) ((size_t) slot * sizeof (Sample)), (GLsizeiptr) ((size_t) count * sizeof (Sample)), data);
                    if (slot == 0)                                   // the segment that crosses the seam ends on this copy
                        glBufferSubData (GL_ARRAY_BUFFER, (GLintptr) ((size_t) capacity * sizeof (Sample)), sizeof (Sample), data);
                    data += count;
                    written += count;
                    left -= count;
                }
            }
            glBindBuffer (GL_ARRAY_BUFFER, 0);
        }

        /** Segments between the points [from, to], numbered since the start. */
        void draw (int64_t from, int64_t to, int stride, int64_t newest)
        {
            while (to - from >= stride)
            {
                const auto slot = from % capacity;
                const auto count = juce::jmin (to - from, (int64_t) capacity - slot) / stride;
                if (count <= 0)
                    return;
                for (GLuint i = 0; i < 2; ++i)
                {
                    glEnableVertexAttribArray (i);
                    glVertexAttribPointer (i, 4, GL_FLOAT, GL_FALSE, (GLsizei) (sizeof (Sample) * (size_t) stride),
                                           reinterpret_cast<const void*> (((size_t) slot + i * (size_t) stride) * sizeof (Sample)));
                    glVertexAttribDivisor (i, 1);
                }
                shader.set ("age", (float) (newest - from));
                shader.set ("stride", (float) stride);
                glDrawArraysInstanced (GL_TRIANGLE_STRIP, 0, 4, (GLsizei) count);
                from += count * stride;
            }
        }

        BeamTracer tracer;
        OrbitCamera camera;
        Shader shader;
        GLuint vao = 0, vbo = 0;
        int capacity = 0;
        int64_t written = 0;
        double lastPosition = -1.0e9;
    };
}

std::unique_ptr<Mode> createBeam() { return std::make_unique<Beam>(); }

} // namespace prisme::gfx
