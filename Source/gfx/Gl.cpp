#include "Gl.h"

namespace prisme::gfx
{

juce::String& shaderErrors()
{
    static juce::String errors;
    return errors;
}

const char* const fullscreenVertex = R"(
out vec2 uv;
void main()
{
    vec2 p = vec2 ((gl_VertexID << 1) & 2, gl_VertexID & 2);
    uv = p;
    gl_Position = vec4 (p * 2.0 - 1.0, 0.0, 1.0);
}
)";

static const char* const fragmentPrelude = R"(
uniform sampler2D palette;
vec3 pal (float t) { return texture (palette, vec2 (clamp (t, 0.0, 1.0) * (255.0 / 256.0) + 0.5 / 256.0, 0.5)).rgb; }
float sq (float x) { return x * x; }
)";

static GLuint compile (GLenum type, const std::string& source, const char* name)
{
    const auto s = glCreateShader (type);
    const auto* text = source.c_str();
    glShaderSource (s, 1, &text, nullptr);
    glCompileShader (s);

    GLint ok = 0;
    glGetShaderiv (s, GL_COMPILE_STATUS, &ok);
    if (ok == 0)
    {
        char log[2048] {};
        glGetShaderInfoLog (s, (GLsizei) sizeof (log) - 1, nullptr, log);
        shaderErrors() << name << (type == GL_VERTEX_SHADER ? " (vertex): " : " (fragment): ") << log << "\n";
    }
    return s;
}

bool Shader::build (const char* name, const char* vertex, const char* fragment)
{
    release();
    const std::string version = "#version 330 core\n";
    const auto vs = compile (GL_VERTEX_SHADER, version + vertex, name);
    const auto fs = compile (GL_FRAGMENT_SHADER, version + fragmentPrelude + fragment, name);
    id = glCreateProgram();
    glAttachShader (id, vs);
    glAttachShader (id, fs);
    glLinkProgram (id);
    glDeleteShader (vs);
    glDeleteShader (fs);

    GLint ok = 0;
    glGetProgramiv (id, GL_LINK_STATUS, &ok);
    if (ok == 0)
    {
        char log[2048] {};
        glGetProgramInfoLog (id, (GLsizei) sizeof (log) - 1, nullptr, log);
        shaderErrors() << name << " (link): " << log << "\n";
    }
    return ok != 0;
}

void Shader::release()
{
    if (id != 0) glDeleteProgram (id);
    id = 0;
    locations.clear();
}

GLint Shader::loc (const char* n)
{
    if (const auto it = locations.find (n); it != locations.end())
        return it->second;
    return locations[n] = glGetUniformLocation (id, n);
}

//==============================================================================
static void setSampling (GLenum filter)
{
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, (GLint) filter);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, (GLint) filter);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

bool Target::ensure (int w, int h, GLenum internalFormat, GLenum filter, bool keepContents)
{
    w = juce::jmax (1, w);
    h = juce::jmax (1, h);
    if (fbo != 0 && w == width && h == height)
        return false;

    const auto old = *this;
    glGenTextures (1, &tex);
    glActiveTexture (GL_TEXTURE0);
    glBindTexture (GL_TEXTURE_2D, tex);
    const auto format = internalFormat == GL_R16F || internalFormat == GL_R32F ? GL_RED
                      : internalFormat == GL_RG16F || internalFormat == GL_RG32F ? GL_RG : GL_RGBA;
    glTexImage2D (GL_TEXTURE_2D, 0, (GLint) internalFormat, w, h, 0, format, GL_FLOAT, nullptr);
    setSampling (filter);

    glGenFramebuffers (1, &fbo);
    glBindFramebuffer (GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D (GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    width = w;
    height = h;
    clear();

    if (old.fbo != 0)
    {
        if (keepContents)
        {
            glBindFramebuffer (GL_READ_FRAMEBUFFER, old.fbo);
            glBindFramebuffer (GL_DRAW_FRAMEBUFFER, fbo);
            glBlitFramebuffer (0, 0, old.width, old.height, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_LINEAR);
        }
        glDeleteFramebuffers (1, &old.fbo);
        glDeleteTextures (1, &old.tex);
    }
    return true;
}

void Target::bind() const
{
    glBindFramebuffer (GL_FRAMEBUFFER, fbo);
    glViewport (0, 0, width, height);
}

void Target::clear() const
{
    bind();
    glClearColor (0.0f, 0.0f, 0.0f, 0.0f);
    glClear (GL_COLOR_BUFFER_BIT);
}

void Target::release()
{
    if (fbo != 0) glDeleteFramebuffers (1, &fbo);
    if (tex != 0) glDeleteTextures (1, &tex);
    *this = {};
}

void DataTexture::upload (int w, int h, GLenum internalFormat, GLenum format, const float* data, GLenum filter)
{
    glActiveTexture (GL_TEXTURE0);
    if (tex == 0) glGenTextures (1, &tex);
    glBindTexture (GL_TEXTURE_2D, tex);
    glPixelStorei (GL_UNPACK_ALIGNMENT, 4);
    if (w != width || h != height)
    {
        glTexImage2D (GL_TEXTURE_2D, 0, (GLint) internalFormat, w, h, 0, format, GL_FLOAT, data);
        setSampling (filter);
        width = w;
        height = h;
    }
    else
    {
        glTexSubImage2D (GL_TEXTURE_2D, 0, 0, 0, w, h, format, GL_FLOAT, data);
    }
}

void DataTexture::release()
{
    if (tex != 0) glDeleteTextures (1, &tex);
    *this = {};
}

//==============================================================================
// Core profiles need a vertex array bound even when no attribute is read. Contexts do not
// share vertex arrays, so each fullscreen draw uses one created on the spot and dropped after.
void drawFullscreen()
{
    GLuint vao = 0;
    glGenVertexArrays (1, &vao);
    glBindVertexArray (vao);
    glDrawArrays (GL_TRIANGLES, 0, 3);
    glBindVertexArray (0);
    glDeleteVertexArrays (1, &vao);
}

//==============================================================================
const char* const LineRenderer::fragment = R"(
in vec2 local;
flat in float len;
flat in float brightness;
in float tint;
flat in float sigma;
out vec4 frag;
float erf (float x)
{
    float s = sign (x), a = abs (x);
    float t = 1.0 + (0.278393 + (0.230389 + 0.078108 * (a * a)) * a) * a;
    t *= t;
    return s - s / (t * t);
}
void main()
{
    float k = 0.70710678 / sigma;
    float across = exp (-sq (local.y * k));
    float along = 0.5 * (erf (local.x * k) - erf ((local.x - len) * k));
    frag = vec4 (pal (tint) * (brightness * across * along), 0.0);
}
)";

bool LineRenderer::init()
{
    glGenVertexArrays (1, &vao);
    glGenBuffers (1, &vbo);
    capacity = 0;

    return shader.build ("line", R"(
layout (location = 0) in vec4 a;     // x, y, brightness, colour
layout (location = 1) in vec4 b;
uniform vec2 size;
uniform float width;
flat out float sigma;
out vec2 local;                      // along / across the segment, in pixels
flat out float len;
flat out float brightness;
out float tint;
void main()
{
    sigma = width;
    vec2 d = b.xy - a.xy;
    len = length (d);
    vec2 dir = len > 1e-4 ? d / len : vec2 (1.0, 0.0);
    len = max (len, 0.04);           // a still beam draws a dot
    float r = sigma * 3.2 + 0.7;
    vec2 corner = vec2 (gl_VertexID & 1, gl_VertexID >> 1);
    local = vec2 (mix (-r, len + r, corner.x), mix (-r, r, corner.y));
    brightness = a.z;
    tint = mix (a.w, b.w, corner.x);
    vec2 p = a.xy + dir * local.x + vec2 (-dir.y, dir.x) * local.y;
    gl_Position = vec4 (p / size * 2.0 - 1.0, 0.0, 1.0);
    if (brightness <= 0.0) gl_Position = vec4 (2.0, 2.0, 2.0, 1.0);
}
)", fragment);
}

void LineRenderer::release()
{
    shader.release();
    if (vao != 0) glDeleteVertexArrays (1, &vao);
    if (vbo != 0) glDeleteBuffers (1, &vbo);
    vao = vbo = 0;
}

void LineRenderer::draw (const std::vector<Point>& points, float sigma, int width, int height, GLuint paletteTex)
{
    if (points.size() < 2)
        return;

    glBindVertexArray (vao);
    glBindBuffer (GL_ARRAY_BUFFER, vbo);
    capacity = juce::jmax (capacity, points.size());
    glBufferData (GL_ARRAY_BUFFER, (GLsizeiptr) (capacity * sizeof (Point)), nullptr, GL_STREAM_DRAW);   // orphan: never wait for the GPU
    glBufferSubData (GL_ARRAY_BUFFER, 0, (GLsizeiptr) (points.size() * sizeof (Point)), points.data());

    for (GLuint i = 0; i < 2; ++i)
    {
        glEnableVertexAttribArray (i);
        glVertexAttribPointer (i, 4, GL_FLOAT, GL_FALSE, sizeof (Point), reinterpret_cast<const void*> (i * sizeof (Point)));
        glVertexAttribDivisor (i, 1);
    }

    shader.use();
    shader.set ("size", (float) width, (float) height);
    shader.set ("width", sigma);
    shader.texture ("palette", 0, paletteTex);

    glEnable (GL_BLEND);
    glBlendFunc (GL_ONE, GL_ONE);
    glDrawArraysInstanced (GL_TRIANGLE_STRIP, 0, 4, (GLsizei) points.size() - 1);
    glDisable (GL_BLEND);
    glBindVertexArray (0);
    glBindBuffer (GL_ARRAY_BUFFER, 0);
}

} // namespace prisme::gfx
