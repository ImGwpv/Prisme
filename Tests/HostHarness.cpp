// A small DAW stand-in. Loads the .vst3, plays synthesised music through it in real time
// and runs a script given on the command line:
//   PrismeHost <plugin.vst3> <outDir> <step> [<step> ...]
//   open | close | wait:<ms> | shot:<name> | set:<param name>=<0..1> | get:<param name> | size:<w>x<h> | click:<x>,<y> | drag:<x>,<y>><x>,<y>
//   cpu:<ms> | rate:<hz> | block:<n> | stop | play | save | restore | cycle:<n>
#include <juce_audio_utils/juce_audio_utils.h>

#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#pragma comment (lib, "psapi.lib")
#include <map>

#include "TestMusic.h"

namespace
{
    double cpuSeconds()
    {
        FILETIME a, b, k, u;
        GetProcessTimes (GetCurrentProcess(), &a, &b, &k, &u);
        const auto s = [] (FILETIME f) { return (double) (((juce::uint64) f.dwHighDateTime << 32) | f.dwLowDateTime) * 1.0e-7; };
        return s (k) + s (u);
    }

    /** CPU seconds of every thread, labelled with its name or the module it runs. */
    std::map<DWORD, std::pair<juce::String, double>> threadTimes()
    {
        std::map<DWORD, std::pair<juce::String, double>> result;
        const auto snap = CreateToolhelp32Snapshot (TH32CS_SNAPTHREAD, 0);
        THREADENTRY32 e {}; e.dwSize = sizeof (e);
        using Query = LONG (WINAPI*) (HANDLE, int, void*, ULONG, ULONG*);
        static const auto query = (Query) GetProcAddress (GetModuleHandleW (L"ntdll.dll"), "NtQueryInformationThread");
        for (auto ok = Thread32First (snap, &e); ok; ok = Thread32Next (snap, &e))
        {
            if (e.th32OwnerProcessID != GetCurrentProcessId()) continue;
            const auto h = OpenThread (THREAD_QUERY_INFORMATION, FALSE, e.th32ThreadID);
            if (h == nullptr) continue;
            FILETIME a, b, k, u;
            GetThreadTimes (h, &a, &b, &k, &u);
            const auto s = [] (FILETIME f) { return (double) (((juce::uint64) f.dwHighDateTime << 32) | f.dwLowDateTime) * 1.0e-7; };
            PWSTR name = nullptr;
            juce::String label;
            if (SUCCEEDED (GetThreadDescription (h, &name)) && name != nullptr) { label = juce::String (name); LocalFree (name); }
            void* start = nullptr;
            HMODULE module = nullptr;
            wchar_t path[MAX_PATH] {};
            if (query != nullptr && query (h, 9, &start, sizeof (start), nullptr) == 0
                && GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR) start, &module))
                GetModuleBaseNameW (GetCurrentProcess(), module, path, MAX_PATH);
            result[e.th32ThreadID] = { label + " [" + juce::String (path) + "] kernel " + juce::String (100.0 * s (k) / juce::jmax (1.0e-9, s (k) + s (u)), 0) + "%", s (k) + s (u) };
            CloseHandle (h);
        }
        CloseHandle (snap);
        return result;
    }

    class Player final : public juce::Thread
    {
    public:
        explicit Player (juce::AudioPluginInstance& p) : Thread ("audio"), plugin (p) { configure (48000, 512); }
        ~Player() override { stopThread (2000); }

        void configure (double sr, int n)
        {
            stopThread (2000);
            plugin.releaseResources();
            rate = sr; block = n;
            synthesise (l, r, rate, 8.0);
            plugin.setRateAndBufferSizeDetails (rate, block);
            plugin.prepareToPlay (rate, block);
            position = 0;
            startThread (Priority::highest);
        }

        void run() override
        {
            juce::AudioBuffer<float> buffer (juce::jmax (2, plugin.getTotalNumOutputChannels()), block);
            juce::MidiBuffer midi;
            auto next = juce::Time::getMillisecondCounterHiRes();
            while (! threadShouldExit())
            {
                for (int i = 0; i < block; ++i)
                {
                    const auto k = (position + (size_t) i) % l.size();
                    buffer.setSample (0, i, l[k]);
                    buffer.setSample (1, i, r[k]);
                }
                if (playing)
                {
                    const auto t0 = juce::Time::getHighResolutionTicks();
                    plugin.processBlock (buffer, midi);
                    const auto us = 1.0e6 * juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0);
                    totalUs = totalUs + us;
                    worstUs = juce::jmax (worstUs.load(), us);
                    ++calls;
                    for (int i = 0; i < block; ++i)
                    {
                        const auto k = (position + (size_t) i) % l.size();
                        if (! juce::exactlyEqual (buffer.getSample (0, i), l[k]) || ! juce::exactlyEqual (buffer.getSample (1, i), r[k])) altered = true;
                    }
                    position += (size_t) block;
                }
                next += 1000.0 * block / rate;
                const auto now = juce::Time::getMillisecondCounterHiRes();
                if (next > now) wait (juce::jmax (1, (int) (next - now)));
            }
        }

        std::atomic<bool> playing { true }, altered { false };
        std::atomic<double> totalUs { 0 }, worstUs { 0 };
        std::atomic<int> calls { 0 };
    private:
        juce::AudioPluginInstance& plugin;
        double rate = 48000; int block = 512;
        std::vector<float> l, r;
        size_t position = 0;
    };

    struct Window final : public juce::DocumentWindow
    {
        explicit Window (juce::AudioProcessorEditor* e) : DocumentWindow ("Prisme test host", juce::Colours::black, 0)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (e, true);
            setTopLeftPosition (60, 60);
            setVisible (true);
        }
        void closeButtonPressed() override {}
    };
}

class HostApp final : public juce::JUCEApplication, private juce::Timer
{
public:
    const juce::String getApplicationName() override    { return "PrismeHost"; }
    const juce::String getApplicationVersion() override { return "1"; }
    void systemRequestedQuit() override                 { quit(); }

    void initialise (const juce::String&) override
    {
        const auto args = getCommandLineParameterArray();
        outDir = juce::File (args[1]);
        outDir.createDirectory();
        log = std::make_unique<juce::FileOutputStream> (outDir.getChildFile ("host.txt"));
        log->setPosition (0); log->truncate();
        steps = args; steps.removeRange (0, 2);

        juce::VST3PluginFormat format;
        juce::OwnedArray<juce::PluginDescription> found;
        format.findAllTypesForFile (found, args[0]);
        say ("types found: " + juce::String (found.size()));
        if (found.isEmpty()) { fail ("plugin not found"); return; }
        say (found[0]->name + " | " + found[0]->manufacturerName + " | " + found[0]->category + " | v" + found[0]->version);
        juce::String error;
        plugin = format.createInstanceFromDescription (*found[0], 48000, 512, error);
        if (plugin == nullptr) { fail (error); return; }
        plugin->enableAllBuses();
        say ("latency " + juce::String (plugin->getLatencySamples()) + ", parameters " + juce::String (plugin->getParameters().size()));
        player = std::make_unique<Player> (*plugin);
        startTimer (50);
    }

    void shutdown() override
    {
        stopTimer();
        window.reset();
        player.reset();
        plugin.reset();
        say ("clean shutdown");
        log.reset();
    }

private:
    void say (const juce::String& s)     { if (log) { *log << s << "\n"; log->flush(); } }
    void fail (const juce::String& s)    { say ("FAIL " + s); setApplicationReturnValue (1); quit(); }

    void open()    { if (window == nullptr) window = std::make_unique<Window> (plugin->createEditorAndMakeActive()); }
    void close()   { window.reset(); }

    void shot (const juce::String& name)
    {
        const auto hwnd = (HWND) window->getPeer()->getNativeHandle();
        RECT r; GetClientRect (hwnd, &r);
        const auto w = r.right, h = r.bottom;
        const auto screen = GetDC (nullptr);
        const auto dc = CreateCompatibleDC (screen);
        const auto bmp = CreateCompatibleBitmap (screen, w, h);
        SelectObject (dc, bmp);
        PrintWindow (hwnd, dc, 1 | 2);          // client area, including GPU content; never other windows
        BITMAPINFO info {}; info.bmiHeader = { sizeof (BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB, 0, 0, 0, 0, 0 };
        std::vector<juce::uint32> px ((size_t) (w * h));
        GetDIBits (dc, bmp, 0, (UINT) h, px.data(), &info, DIB_RGB_COLORS);
        DeleteObject (bmp); DeleteDC (dc); ReleaseDC (nullptr, screen);
        juce::Image image (juce::Image::RGB, w, h, false, juce::SoftwareImageType());
        double sum = 0;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                const juce::Colour c (px[(size_t) (y * w + x)] | 0xff000000);
                image.setPixelAt (x, y, c);
                sum += c.getPerceivedBrightness();
            }
        const auto f = outDir.getChildFile (name + ".png");
        f.deleteFile();
        juce::FileOutputStream out (f);
        juce::PNGImageFormat().writeImageToStream (image, out);
        say ("shot " + name + " " + juce::String (w) + "x" + juce::String (h) + " mean brightness " + juce::String (sum / (w * h), 4));
    }

    void timerCallback() override
    {
        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (now < resumeAt) return;
        if (measuring)
        {
            measuring = false;
            const auto wall = (now - cpuStart) * 0.001;
            say ("cpu " + label + ": " + juce::String (100.0 * (cpuSeconds() - cpuBefore) / wall, 1) + " % of one core; processBlock mean "
                 + juce::String (player->totalUs / juce::jmax (1, player->calls.load()), 2) + " us, worst " + juce::String (player->worstUs, 1) + " us");
            for (auto& [threadId, t] : threadTimes())
                if (const auto d = t.second - threadsBefore[threadId].second; d / wall > 0.005)
                    say ("      " + juce::String (100.0 * d / wall, 1) + " %  " + t.first);
        }
        if (steps.isEmpty()) { say (player->altered ? "FAIL audio altered" : "audio passed through bit-exact"); quit(); return; }

        const auto step = steps[0]; steps.remove (0);
        const auto verb = step.upToFirstOccurrenceOf (":", false, false), arg = step.fromFirstOccurrenceOf (":", false, false);
        if (verb == "open") open();
        else if (verb == "close") close();
        else if (verb == "wait") resumeAt = now + arg.getDoubleValue();
        else if (verb == "shot") shot (arg);
        else if (verb == "stop") player->playing = false;
        else if (verb == "play") player->playing = true;
        else if (verb == "rate") { rate = arg.getDoubleValue(); player->configure (rate, block); }
        else if (verb == "block") { block = arg.getIntValue(); player->configure (rate, block); }
        else if (verb == "size") window->getContentComponent()->setSize (arg.getIntValue(), arg.fromFirstOccurrenceOf ("x", false, false).getIntValue());
        else if (verb == "click") drag (parsePoint (arg), parsePoint (arg));
        else if (verb == "drag") drag (parsePoint (arg.upToFirstOccurrenceOf (">", false, false)), parsePoint (arg.fromFirstOccurrenceOf (">", false, false)));
        else if (verb == "save") plugin->getStateInformation (saved);
        else if (verb == "restore") plugin->setStateInformation (saved.getData(), (int) saved.getSize());
        else if (verb == "cycle") { if (arg.getIntValue() > 0) { if (window) close(); else open(); steps.insert (0, "cycle:" + juce::String (arg.getIntValue() - 1)); resumeAt = now + 120; } }
        else if (verb == "cpu")
        {
            label = arg.fromFirstOccurrenceOf (",", false, false);
            measuring = true; cpuStart = now; cpuBefore = cpuSeconds(); threadsBefore = threadTimes(); resumeAt = now + arg.getDoubleValue();
            player->totalUs = 0; player->worstUs = 0; player->calls = 0;
        }
        else if (verb == "set" || verb == "get")
        {
            const auto name = arg.upToFirstOccurrenceOf ("=", false, false);
            for (auto* p : plugin->getParameters())
                if (p->getName (64) == name)
                {
                    if (verb == "set") p->setValueNotifyingHost (arg.fromFirstOccurrenceOf ("=", false, false).getFloatValue());
                    else say (name + " = " + p->getText (p->getValue(), 32));
                    return;
                }
            say ("FAIL no parameter " + name);
        }
    }

    /** Sends mouse messages straight to the plugin window; the real pointer does not move. */
    void drag (juce::Point<int> from, juce::Point<int> to)
    {
        auto target = (HWND) window->getPeer()->getNativeHandle();
        // The plugin view is the first child window; the OpenGL surface inside it ignores the mouse.
        if (const auto child = GetWindow (target, GW_CHILD)) target = child;
        if (const auto child = GetWindow (target, GW_CHILD)) { wchar_t n[64] {}; GetClassNameW (child, n, 63); if (juce::String (n).startsWith ("JUCE")) target = child; }
        const auto at = [] (juce::Point<int> p) { return MAKELPARAM (p.x, p.y); };
        SendMessageW (target, WM_MOUSEMOVE, 0, at (from));
        SendMessageW (target, WM_LBUTTONDOWN, MK_LBUTTON, at (from));
        if (from != to)
            for (int i = 1; i <= 8; ++i)
                SendMessageW (target, WM_MOUSEMOVE, MK_LBUTTON, at (from + (to - from) * i / 8));
        SendMessageW (target, WM_LBUTTONUP, 0, at (to));
    }

    static juce::Point<int> parsePoint (const juce::String& s)   { return { s.getIntValue(), s.fromFirstOccurrenceOf (",", false, false).getIntValue() }; }

    juce::File outDir;
    std::unique_ptr<juce::FileOutputStream> log;
    juce::StringArray steps;
    std::unique_ptr<juce::AudioPluginInstance> plugin;
    std::unique_ptr<Player> player;
    std::unique_ptr<Window> window;
    juce::MemoryBlock saved;
    juce::String label;
    std::map<DWORD, std::pair<juce::String, double>> threadsBefore;
    double resumeAt = 0, cpuStart = 0, cpuBefore = 0, rate = 48000;
    int block = 512;
    bool measuring = false;
};

START_JUCE_APPLICATION (HostApp)
