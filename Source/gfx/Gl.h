#pragma once

#include <juce_opengl/juce_opengl.h>

#include <string>
#include <unordered_map>
#include <vector>

namespace prisme::gfx
{

using namespace juce::gl;

/** Collects compile/link errors, so a failure is reported instead of showing a black window. */
juce::String& shaderErrors();

class Shader
{
public:
    /** Sources are written without #version; the shared helpers are prepended to the fragment stage. */
    bool build (const char* name, const char* vertex, const char* fragment);
    void release();
    void use() const                      { glUseProgram (id); }

    void set (const char* n, float v)                             { glUniform1f (loc (n), v); }
    void set (const char* n, int v)                               { glUniform1i (loc (n), v); }
    void set (const char* n, float a, float b)                    { glUniform2f (loc (n), a, b); }
    void set (const char* n, float a, float b, float c)           { glUniform3f (loc (n), a, b, c); }
    void set (const char* n, float a, float b, float c, float d)  { glUniform4f (loc (n), a, b, c, d); }
    void setArray (const char* n, const float* v, int count)      { glUniform1fv (loc (n), count, v); }
    void setArray2 (const char* n, const float* v, int count)     { glUniform2fv (loc (n), count, v); }
    void setArray4 (const char* n, const float* v, int count)     { glUniform4fv (loc (n), count, v); }
    void texture (const char* n, int unit, GLuint tex)
    {
        glActiveTexture ((GLenum) (GL_TEXTURE0 + unit));
        glBindTexture (GL_TEXTURE_2D, tex);
        set (n, unit);
    }

private:
    GLint loc (const char* n);
    GLuint id = 0;
    std::unordered_map<std::string, GLint> locations;
};

/** Vertex stage that covers the viewport with one triangle and outputs vec2 uv (0..1). */
extern const char* const fullscreenVertex;

/** Texture with a framebuffer attached. */
struct Target
{
    GLuint fbo = 0, tex = 0;
    int width = 0, height = 0;

    /** (Re)allocates when the size changes; returns true if it did. Existing contents are stretched to fit. */
    bool ensure (int w, int h, GLenum internalFormat, GLenum filter = GL_LINEAR, bool keepContents = false);
    void bind() const;
    void clear() const;
    void release();
};

struct PingPong
{
    Target a, b;
    bool ensure (int w, int h, GLenum format, GLenum filter = GL_LINEAR, bool keep = false)
    {
        const auto x = a.ensure (w, h, format, filter, keep);
        return b.ensure (w, h, format, filter, keep) || x;
    }
    void swap()      { std::swap (a, b); }
    void release()   { a.release(); b.release(); }
};

/** Float data uploaded from the CPU. */
struct DataTexture
{
    GLuint tex = 0;
    int width = 0, height = 0;
    void upload (int w, int h, GLenum internalFormat, GLenum format, const float* data, GLenum filter = GL_LINEAR);
    void release();
};

/** Draws glowing polylines. Every segment integrates a Gaussian beam along its length, so
    joints are seamless and there is no aliasing at any width. */
class LineRenderer
{
public:
    struct Point { float x, y, brightness, colour; };     // pixels; brightness of the segment that starts here

    static const char* const fragment;     // needs local, len, brightness, sigma and tint

    bool init();
    void release();
    void draw (const std::vector<Point>&, float sigmaPixels, int width, int height, GLuint palette);

private:
    Shader shader;
    GLuint vao = 0, vbo = 0;
    size_t capacity = 0;
};

void drawFullscreen();

} // namespace prisme::gfx
