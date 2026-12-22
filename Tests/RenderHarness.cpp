// Runs the real analyser and the real renderer on synthesised music, off screen.
//   PrismeRender <outDir> <mode|all> [width height] [option=value ...]
// With film=<fps>, every image is also appended to <outDir>/film.rgb (raw RGB, top row first);
// tour=<seconds> then changes mode at that interval, starting from the one given.
#include "dsp/AnalysisHistory.h"
#include "dsp/Analyzer.h"
#include "gfx/Renderer.h"
#include "TestMusic.h"

#define NOMINMAX
#include <windows.h>

#include <chrono>
#include <cstdio>
#include <map>

using namespace prisme;
using namespace juce::gl;

namespace
{
    struct GlWindow
    {
        HWND window = nullptr; HDC dc = nullptr; HGLRC context = nullptr;

        bool create()
        {
            WNDCLASSW wc {};
            wc.style = CS_OWNDC; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW (nullptr); wc.lpszClassName = L"PrismeRender";
            RegisterClassW (&wc);
            window = CreateWindowW (wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr, wc.hInstance, nullptr);
            dc = GetDC (window);
            PIXELFORMATDESCRIPTOR pfd {};
            pfd.nSize = sizeof (pfd); pfd.nVersion = 1;
            pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
            pfd.iPixelType = PFD_TYPE_RGBA; pfd.cColorBits = 32;
            SetPixelFormat (dc, ChoosePixelFormat (dc, &pfd), &pfd);
            const auto legacy = wglCreateContext (dc);
            wglMakeCurrent (dc, legacy);
            using Create = HGLRC (WINAPI*) (HDC, HGLRC, const int*);
            const auto create = (Create) wglGetProcAddress ("wglCreateContextAttribsARB");
            const int attributes[] { 0x2091, 3, 0x2092, 3, 0x9126, 1, 0 };       // 3.3 core, as in the plugin
            context = create != nullptr ? create (dc, nullptr, attributes) : nullptr;
            if (context == nullptr) return false;
            wglMakeCurrent (dc, context);
            wglDeleteContext (legacy);
            juce::gl::loadFunctions();
            return true;
        }
    };

    juce::Image sheet;
    int sheetIndex = 0;

    /** Half-size overview of every shot: two columns. */
    void addToSheet (const juce::Image& image)
    {
        const auto w = image.getWidth() * 3 / 5, h = image.getHeight() * 3 / 5;
        const auto rows = sheetIndex / 2 + 1;
        juce::Image next (juce::Image::RGB, w * 2 + 4, rows * (h + 4), true, juce::SoftwareImageType());
        juce::Graphics g (next);
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        if (sheet.isValid()) g.drawImageAt (sheet, 0, 0);
        g.drawImageWithin (image, (sheetIndex % 2) * (w + 4), (rows - 1) * (h + 4), w, h, juce::RectanglePlacement::stretchToFit);
        sheet = next;
        ++sheetIndex;
    }

    void writePng (const juce::File& file, const juce::Image& image)
    {
        file.deleteFile();
        juce::FileOutputStream out (file);
        juce::PNGImageFormat().writeImageToStream (image, out);
    }

    void savePng (const juce::File& file, int w, int h)
    {
        std::vector<juce::uint8> px ((size_t) (w * h * 4));
        glReadPixels (0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        juce::Image image (juce::Image::RGB, w, h, false, juce::SoftwareImageType());
        {
            juce::Image::BitmapData d (image, juce::Image::BitmapData::writeOnly);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    const auto* p = px.data() + (size_t) (((h - 1 - y) * w + x) * 4);
                    d.setPixelColour (x, y, juce::Colour (p[0], p[1], p[2]));
                }
        }
        writePng (file, image);
        addToSheet (image);
    }
}

int main (int argc, char** argv)
{
    juce::StringArray args (argv + 1, argc - 1);
    std::map<juce::String, float> options;
    for (int i = args.size(); --i >= 0;)
        if (args[i].containsChar ('='))
        {
            options[args[i].upToFirstOccurrenceOf ("=", false, false)] = args[i].fromFirstOccurrenceOf ("=", false, false).getFloatValue();
            args.remove (i);
        }
    const auto option = [&] (const char* n, float d) { const auto it = options.find (n); return it == options.end() ? d : it->second; };

    const juce::File outDir (juce::File::getCurrentWorkingDirectory().getChildFile (args[0]));
    outDir.createDirectory();
    const auto w = args.size() > 2 ? args[2].getIntValue() : 960, h = args.size() > 3 ? args[3].getIntValue() : 540;
    const auto seconds = (double) option ("seconds", 5.0f), sr = (double) option ("sr", 48000.0f), fps = (double) option ("fps", 60.0f);
    const auto block = (int) option ("block", 512.0f);

    GlWindow gl;
    if (! gl.create()) { std::printf ("no OpenGL 3.3 context\n"); return 2; }
    std::printf ("%s\n", (const char*) glGetString (GL_RENDERER));

    std::vector<float> l, r;
    synthesise (l, r, sr, seconds);
    if (option ("mono", 0) > 0) r = l;
    if (option ("silence", 0) > 0) { std::fill (l.begin(), l.end(), 0.0f); r = l; }
    if (const auto tone = option ("tone", 0); tone > 0)
        for (size_t i = 0; i < l.size(); ++i) l[i] = r[i] = 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * tone * (double) i / sr);

    int exitCode = 0;
    for (int mode = 0; mode < kNumModes; ++mode)
    {
        const juce::String name (kModes[(size_t) mode].name);
        if (args[1] != "all" && ! args[1].equalsIgnoreCase (name))
            continue;

        AnalysisHistory history;
        history.setSampleRate (sr);
        Analyzer analyzer;
        analyzer.setSettings ({ option ("attack", 6), option ("release", 220), option ("smooth", 0.25f) });
        analyzer.prepare (sr);
        gfx::Renderer renderer (history);
        if (! renderer.init()) { std::printf ("%s\n", gfx::shaderErrors().toRawUTF8()); return 3; }

        RenderSettings s;
        s.mode = (ModeId) mode;
        s.palette = (int) option ("palette", 0);
        s.variation[(size_t) mode] = option ("variation", kModes[(size_t) mode].variationDefault);
        s.trail = option ("trail", s.trail);
        s.glow = option ("glow", s.glow);
        s.orbit = option ("orbit", s.orbit);
        s.intensity = option ("intensity", s.intensity);
        s.sensitivityDb = option ("sens", 0);
        s.highQuality = option ("hq", 1) > 0;

        gfx::Target target;
        target.ensure (w, h, GL_RGBA8);

        const auto hop = analyzer.getHopSize();
        std::array<std::vector<float>, kBands> bands;
        std::array<float*, kBands> bandPtr;
        for (size_t b = 0; b < bands.size(); ++b) { bands[b].resize ((size_t) hop); bandPtr[b] = bands[b].data(); }

        const auto tour = option ("tour", 0), skip = option ("skip", 1);
        const auto filmFps = (double) option ("film", 0);
        std::unique_ptr<juce::FileOutputStream> film;
        if (filmFps > 0)
        {
            film = std::make_unique<juce::FileOutputStream> (outDir.getChildFile ("film.rgb"));
            film->setPosition (0);
            film->truncate();
        }

        const auto shots = (int) option ("shots", 3);
        const auto totalFrames = (int) (seconds * fps);
        size_t fed = 0;
        double cpu = 0, gpuWait = 0;
        for (int i = 0; i < totalFrames; ++i)
        {
            // Audio arrives in whole blocks, as from a host.
            const auto due = (size_t) ((double) (i + 1) / fps * sr) / (size_t) block * (size_t) block;
            while (fed + (size_t) hop <= std::min (due, l.size()))
            {
                AnalysisFrame a;
                analyzer.processHop (l.data() + fed, r.data() + fed, a, bandPtr.data());
                std::array<const float*, AnalysisHistory::numChannels> ch { l.data() + fed, r.data() + fed };
                for (size_t b = 0; b < bands.size(); ++b) ch[2 + b] = bandPtr[b];
                history.push (a, ch.data(), hop);
                fed += (size_t) hop;
            }

            if (tour > 0.0f)
            {
                static constexpr std::array<std::pair<ModeId, int>, 5> stops {{ { ModeId::beam, 0 }, { ModeId::strata, 4 }, { ModeId::fluid, 6 }, { ModeId::terrain, 2 }, { ModeId::halo, 3 } }};
                const auto& stop = stops[(size_t) juce::jmax (0.0, (i / fps - skip) / tour) % stops.size()];
                s.mode = stop.first;
                s.palette = stop.second;
            }

            target.bind();
            const auto t0 = std::chrono::steady_clock::now();
            renderer.render ({ 0, 0, w, h }, option ("scale", 1), 1.0 / fps, s);
            const auto t1 = std::chrono::steady_clock::now();
            glFinish();
            const auto t2 = std::chrono::steady_clock::now();
            if (i > 30)
            {
                cpu += std::chrono::duration<double, std::milli> (t1 - t0).count();
                gpuWait += std::chrono::duration<double, std::milli> (t2 - t0).count();
            }

            if (film != nullptr && i / fps >= skip && (int) (i * filmFps / fps) != (int) ((i - 1) * filmFps / fps))
            {
                std::vector<juce::uint8> px ((size_t) (w * h * 3));
                target.bind();
                glPixelStorei (GL_PACK_ALIGNMENT, 1);
                glReadPixels (0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px.data());
                for (int y = h; --y >= 0;)
                    film->write (px.data() + (size_t) (y * w * 3), (size_t) (w * 3));
            }

            for (int k = 0; k < shots; ++k)
                if (i == (int) (totalFrames * (0.55 + 0.42 * k / std::max (1, shots - 1))) - 1 || (shots == 1 && i == totalFrames - 1))
                {
                    target.bind();
                    savePng (outDir.getChildFile (name.toLowerCase() + "_" + juce::String (k) + ".png"), w, h);
                }
        }

        const auto error = glGetError();
        std::printf ("%-9s submit %.2f ms, complete %.2f ms per image%s\n", name.toRawUTF8(), cpu / (totalFrames - 31), gpuWait / (totalFrames - 31),
                     error != 0 ? ("  GL ERROR 0x" + juce::String::toHexString ((int) error)).toRawUTF8() : "");
        if (gfx::shaderErrors().isNotEmpty()) { std::printf ("%s\n", gfx::shaderErrors().toRawUTF8()); exitCode = 3; }
        if (error != 0) exitCode = 4;
        renderer.release();
        target.release();
    }
    writePng (outDir.getChildFile ("sheet.png"), sheet);
    return exitCode;
}
