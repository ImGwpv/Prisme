#include "Renderer.h"

namespace prisme::gfx
{

namespace
{
    struct Rgb { float r, g, b; };

    Rgb toLinear (uint32_t hex)
    {
        const auto f = [] (uint32_t v) { const auto x = (float) v / 255.0f; return x <= 0.04045f ? x / 12.92f : std::pow ((x + 0.055f) / 1.055f, 2.4f); };
        return { f ((hex >> 16) & 255), f ((hex >> 8) & 255), f (hex & 255) };
    }

    // OKLab, blended along hue: yellow to blue goes through green instead of through grey.
    Rgb toOklab (Rgb c)
    {
        const auto l = std::cbrt (0.4122214708f * c.r + 0.5363325363f * c.g + 0.0514459929f * c.b);
        const auto m = std::cbrt (0.2119034982f * c.r + 0.6806995451f * c.g + 0.1073969566f * c.b);
        const auto s = std::cbrt (0.0883024619f * c.r + 0.2817188376f * c.g + 0.6299787005f * c.b);
        return { 0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s,
                 1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s,
                 0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s };
    }

    Rgb fromOklab (Rgb c)
    {
        const auto cube = [] (float x) { return x * x * x; };
        const auto l = cube (c.r + 0.3963377774f * c.g + 0.2158037573f * c.b);
        const auto m = cube (c.r - 0.1055613458f * c.g - 0.0638541728f * c.b);
        const auto s = cube (c.r - 0.0894841775f * c.g - 1.2914855480f * c.b);
        return { juce::jmax (0.0f,  4.0767416621f * l - 3.3077115913f * m + 0.2309699292f * s),
                 juce::jmax (0.0f, -1.2684380046f * l + 2.6097574011f * m - 0.3413193965f * s),
                 juce::jmax (0.0f, -0.0041960863f * l - 0.7034186147f * m + 1.7076147010f * s) };
    }

    const char* const mixFragment = R"(
in vec2 uv; out vec4 frag;
uniform sampler2D a, b; uniform float t;
void main() { frag = vec4 (texture (a, uv).rgb * (1.0 - t) + texture (b, uv).rgb * t, 1.0); }
)";

    // 13-tap downsample: stable under motion, no flicker from single bright pixels.
    const char* const downFragment = R"(
in vec2 uv; out vec4 frag;
uniform sampler2D src; uniform vec2 px; uniform int first;
vec3 s (float x, float y) { return min (texture (src, uv + vec2 (x, y) * px).rgb, vec3 (60.0)); }
vec3 soft (vec3 c) { return c / (1.0 + max (c.r, max (c.g, c.b)) * 0.08); }
void main()
{
    vec3 a = s (-2.0, 2.0), b = s (0.0, 2.0), c = s (2.0, 2.0);
    vec3 d = s (-2.0, 0.0), e = s (0.0, 0.0), f = s (2.0, 0.0);
    vec3 g = s (-2.0, -2.0), h = s (0.0, -2.0), i = s (2.0, -2.0);
    vec3 j = s (-1.0, 1.0), k = s (1.0, 1.0), l = s (-1.0, -1.0), m = s (1.0, -1.0);
    vec3 r = e * 0.125 + (a + c + g + i) * 0.03125 + (b + d + f + h) * 0.0625 + (j + k + l + m) * 0.125;
    frag = vec4 (first == 1 ? soft (r) : r, 1.0);
}
)";

    const char* const upFragment = R"(
in vec2 uv; out vec4 frag;
uniform sampler2D src; uniform vec2 px; uniform float gain;
vec3 s (float x, float y) { return texture (src, uv + vec2 (x, y) * px).rgb; }
void main()
{
    vec3 r = s (0.0, 0.0) * 4.0 + (s (-1.0, 0.0) + s (1.0, 0.0) + s (0.0, -1.0) + s (0.0, 1.0)) * 2.0
           + s (-1.0, -1.0) + s (1.0, -1.0) + s (-1.0, 1.0) + s (1.0, 1.0);
    frag = vec4 (r * gain / 16.0, 1.0);
}
)";

    const char* const compositeFragment = R"(
in vec2 uv; out vec4 frag;
uniform sampler2D scene, bloom;
uniform float glow, exposure, opacity;
uniform vec3 tint;
void main()
{
    vec3 c = texture (scene, uv).rgb + texture (bloom, uv).rgb * tint * glow;
    c = 1.0 - exp (-c * exposure);
    c = pow (c * opacity, vec3 (1.0 / 2.2));
    // Ordered noise below one 8-bit step: dark halos stay smooth instead of banding.
    float n = fract (52.9829189 * fract (dot (gl_FragCoord.xy, vec2 (0.06711056, 0.00583715))));
    frag = vec4 (c + (n - 0.5) / 255.0, 1.0);
}
)";
}

void resampleSpectrum (const std::array<float, kSpecBands>& y, float* dest, int n, int stride)
{
    for (int i = 0; i < n; ++i)
    {
        const auto p = ((float) i + 0.5f) / (float) n * (float) kSpecBands - 0.5f;
        const auto k = (int) std::floor (p);
        const auto t = p - (float) k;
        const auto at = [&y] (int j) { return y[(size_t) juce::jlimit (0, kSpecBands - 1, j)]; };
        const auto a = at (k - 1), b = at (k), c = at (k + 1), d = at (k + 2);
        dest[i * stride] = juce::jlimit (0.0f, 1.0f, b + 0.5f * t * (c - a + t * (2.0f * a - 5.0f * b + 4.0f * c - d + t * (3.0f * (b - c) + d - a))));
    }
}

bool Renderer::init()
{
    shaderErrors().clear();
    modes[(size_t) ModeId::beam]     = createBeam();
    modes[(size_t) ModeId::spectrum] = createSpectrum();
    modes[(size_t) ModeId::strata]   = createStrata();
    modes[(size_t) ModeId::halo]     = createHalo();
    modes[(size_t) ModeId::cymatics] = createCymatics();
    modes[(size_t) ModeId::fluid]    = createFluid();
    modes[(size_t) ModeId::terrain]  = createTerrain();
    modes[(size_t) ModeId::line]     = createLine();

    const bool a = mixShader.build ("mix", fullscreenVertex, mixFragment);
    const bool b = downShader.build ("bloom down", fullscreenVertex, downFragment);
    const bool c = upShader.build ("bloom up", fullscreenVertex, upFragment);
    const bool d = compositeShader.build ("composite", fullscreenVertex, compositeFragment);
    return a && b && c && d;
}

void Renderer::release()
{
    for (size_t i = 0; i < modes.size(); ++i)
        if (modes[i] != nullptr && modeReady[i])
            modes[i]->release();

    modes = {};
    modeReady = {};
    for (auto& s : scenes) s.release();
    for (auto& b : bloom) b.release();
    mixed.release();
    mixShader.release();
    downShader.release();
    upShader.release();
    compositeShader.release();
    paletteTexture.release();
    paletteKey = {};
    current = outgoing = -1;
    transition = 1.0f;
}

void Renderer::updatePalette (const RenderSettings& s)
{
    const auto& p = kPalettes[(size_t) juce::jlimit (0, kCustomPalette, s.palette)];
    std::array<uint32_t, 4> key { p.low, p.mid, p.high, p.glow };
    if (s.palette == kCustomPalette)
        key = { s.customColours[0], s.customColours[1], s.customColours[2], s.customColours[1] };

    if (key == paletteKey && paletteTexture.tex != 0)
        return;
    paletteKey = key;

    const std::array<Rgb, 3> stops { toOklab (toLinear (key[0])), toOklab (toLinear (key[1])), toOklab (toLinear (key[2])) };
    std::array<float, 256 * 4> data;
    for (size_t i = 0; i < 256; ++i)
    {
        const auto x = (float) i / 255.0f * 2.0f;
        const auto& a = stops[x < 1.0f ? 0 : 1];
        const auto& b = stops[x < 1.0f ? 1 : 2];
        const auto t = x < 1.0f ? x : x - 1.0f;
        const auto chromaA = std::hypot (a.g, a.b), chromaB = std::hypot (b.g, b.b);
        const auto hueA = std::atan2 (a.b, a.g);
        const auto turn = std::remainder (std::atan2 (b.b, b.g) - hueA, juce::MathConstants<float>::twoPi);
        const auto chroma = chromaA + (chromaB - chromaA) * t, hue = hueA + turn * t;
        const auto c = fromOklab ({ a.r + (b.r - a.r) * t, chroma * std::cos (hue), chroma * std::sin (hue) });
        data[i * 4] = c.r; data[i * 4 + 1] = c.g; data[i * 4 + 2] = c.b; data[i * 4 + 3] = 1.0f;
    }
    paletteTexture.upload (256, 1, GL_RGBA16F, GL_RGBA, data.data());

    // The halo multiplies light that is already coloured, so it only needs the ratio between channels.
    const auto g = toLinear (key[3]);
    const auto m = juce::jmax (0.05f, juce::jmax (g.r, g.g, g.b));
    glowTint = { 0.25f + 0.75f * g.r / m, 0.25f + 0.75f * g.g / m, 0.25f + 0.75f * g.b / m };
}

void Renderer::renderBloom (int width, int height)
{
    int w = width, h = height;
    downShader.use();
    auto src = mixed.tex;
    int srcW = width, srcH = height;

    for (int i = 0; i < bloomLevels; ++i)
    {
        w = juce::jmax (2, w / 2);
        h = juce::jmax (2, h / 2);
        bloom[(size_t) i].ensure (w, h, GL_RGBA16F);
        bloom[(size_t) i].bind();
        downShader.use();
        downShader.set ("px", 1.0f / (float) srcW, 1.0f / (float) srcH);
        downShader.set ("first", i == 0 ? 1 : 0);
        downShader.texture ("src", 0, src);
        drawFullscreen();
        src = bloom[(size_t) i].tex;
        srcW = w;
        srcH = h;
    }

    upShader.use();
    glEnable (GL_BLEND);
    glBlendFunc (GL_ONE, GL_ONE);
    for (int i = bloomLevels - 2; i >= 0; --i)
    {
        const auto& from = bloom[(size_t) i + 1];
        bloom[(size_t) i].bind();
        upShader.set ("px", 1.0f / (float) from.width, 1.0f / (float) from.height);
        upShader.set ("gain", 0.72f);      // each wider halo is fainter: light stays near its source
        upShader.texture ("src", 0, from.tex);
        drawFullscreen();
    }
    glDisable (GL_BLEND);
}

void Renderer::render (juce::Rectangle<int> area, float scale, double dt, const RenderSettings& s)
{
    GLint output = 0;
    glGetIntegerv (GL_FRAMEBUFFER_BINDING, &output);

    const auto w = area.getWidth(), h = area.getHeight();
    if (w < 8 || h < 8)
        return;

    glDisable (GL_DEPTH_TEST);
    glDisable (GL_SCISSOR_TEST);
    glDisable (GL_CULL_FACE);
    glDisable (GL_BLEND);
    glColorMask (GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    dt = juce::jlimit (0.0, 0.1, dt);
    sampleRate = history.getSampleRate();
    clock.update (history.getEnd(), sampleRate, dt, s.freeze);
    history.read (clock.getPosition(), frame);
    const auto audioDt = juce::jlimit (0.0, 0.1, (clock.getPosition() - clock.getPrevious()) / sampleRate);
    if (! s.freeze)
        visual.update (frame, s, (float) audioDt);
    updatePalette (s);

    std::array<float, kBands> onset {};
    for (size_t b = 0; b < onset.size(); ++b)
    {
        if (onsetsKnown && frame.onsetCount[b] != seenOnsets[b])
            onset[b] = frame.onsetStrength[b] * juce::jmin (1.0f, visual.fast[b] * 1.6f);
        seenOnsets[b] = frame.onsetCount[b];
    }
    onsetsKnown = true;

    if (const auto wanted = (int) s.mode; wanted != current)
    {
        outgoing = current;
        current = wanted;
        transition = outgoing < 0 ? 1.0f : 0.0f;
        std::swap (scenes[0], scenes[1]);
    }
    transition = juce::jmin (1.0f, transition + (float) dt / 0.35f);
    if (transition >= 1.0f)
        outgoing = -1;

    const auto draw = [&] (int index, Target& target)
    {
        const auto i = (size_t) index;
        if (! modeReady[i])
            modeReady[i] = modes[i]->init();

        target.ensure (w, h, GL_RGBA16F);
        target.clear();
        const Frame f { frame, visual, history, s, clock.getPosition(), clock.getPrevious(), sampleRate, (float) audioDt,
                        w, h, scale, s.variation[i], paletteTexture.tex, onset };
        if (modeReady[i])
            modes[i]->render (f, target);
    };

    draw (current, scenes[0]);
    if (outgoing >= 0)
        draw (outgoing, scenes[1]);

    mixed.ensure (w, h, GL_RGBA16F);
    mixed.bind();
    mixShader.use();
    mixShader.texture ("a", 0, outgoing >= 0 ? scenes[1].tex : scenes[0].tex);
    mixShader.texture ("b", 1, scenes[0].tex);
    mixShader.set ("t", transition * transition * (3.0f - 2.0f * transition));
    drawFullscreen();

    renderBloom (w, h);

    glBindFramebuffer (GL_FRAMEBUFFER, (GLuint) output);
    glViewport (area.getX(), area.getY(), w, h);
    compositeShader.use();
    compositeShader.texture ("scene", 0, mixed.tex);
    compositeShader.texture ("bloom", 1, bloom[0].tex);
    compositeShader.set ("glow", s.glow * 0.30f);
    compositeShader.set ("exposure", s.brightness * 1.6f);
    compositeShader.set ("opacity", s.opacity);
    compositeShader.set ("tint", glowTint[0], glowTint[1], glowTint[2]);
    drawFullscreen();

    // Leave the context the way the interface renderer expects it.
    for (int unit = 3; unit >= 0; --unit)
    {
        glActiveTexture ((GLenum) (GL_TEXTURE0 + unit));
        glBindTexture (GL_TEXTURE_2D, 0);
    }
    glUseProgram (0);
}

} // namespace prisme::gfx
