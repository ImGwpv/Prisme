#include "FramePacer.h"

#include <juce_core/juce_core.h>

#if JUCE_WINDOWS
 #define NOMINMAX
 #include <windows.h>
 #include <dxgi.h>
 #pragma comment (lib, "dxgi.lib")
 #ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
  #define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 2
 #endif
#endif

namespace prisme::gfx
{

#if JUCE_WINDOWS

FramePacer::FramePacer()
{
    timer = CreateWaitableTimerExW (nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (timer == nullptr)                            // before Windows 10 1803
        timer = CreateWaitableTimerW (nullptr, FALSE, nullptr);
}

FramePacer::~FramePacer()
{
    if (output != nullptr)
        static_cast<IDXGIOutput*> (output)->Release();
    if (timer != nullptr)
        CloseHandle (timer);
}

void FramePacer::lookUpScreen (void* window)
{
    const auto wanted = MonitorFromWindow (static_cast<HWND> (window), MONITOR_DEFAULTTONEAREST);

    MONITORINFOEXW info {};
    info.cbSize = sizeof (info);
    DEVMODEW mode {};
    mode.dmSize = sizeof (mode);
    if (GetMonitorInfoW (wanted, &info) && EnumDisplaySettingsW (info.szDevice, ENUM_CURRENT_SETTINGS, &mode))
        period = 1000.0 / juce::jlimit (24.0, 500.0, mode.dmDisplayFrequency > 1 ? (double) mode.dmDisplayFrequency : 60.0);

    if (wanted == monitor)
        return;

    if (output != nullptr)
        static_cast<IDXGIOutput*> (output)->Release();
    output = nullptr;
    monitor = wanted;

    IDXGIFactory1* factory = nullptr;
    if (FAILED (CreateDXGIFactory1 (__uuidof (IDXGIFactory1), reinterpret_cast<void**> (&factory))))
        return;

    IDXGIAdapter1* adapter = nullptr;
    for (UINT a = 0; output == nullptr && factory->EnumAdapters1 (a, &adapter) == S_OK; ++a)
    {
        IDXGIOutput* candidate = nullptr;
        for (UINT o = 0; output == nullptr && adapter->EnumOutputs (o, &candidate) == S_OK; ++o)
        {
            DXGI_OUTPUT_DESC desc {};
            if (SUCCEEDED (candidate->GetDesc (&desc)) && desc.Monitor == wanted)
                output = candidate;
            else
                candidate->Release();
        }
        adapter->Release();
    }
    factory->Release();
}

void FramePacer::waitForBlank()
{
    const auto now = [] { return juce::Time::getMillisecondCounterHiRes(); };
    const auto before = now();
    if (output != nullptr && SUCCEEDED (static_cast<IDXGIOutput*> (output)->WaitForVBlank()) && now() - before > 0.02)
        return;

    // Screen asleep, remote session, virtual display: keep the same rhythm with a timer.
    LARGE_INTEGER due;
    due.QuadPart = -(LONGLONG) (period * 10000.0);
    if (timer != nullptr && SetWaitableTimer (timer, &due, 0, nullptr, nullptr, FALSE))
        WaitForSingleObject (timer, 200);
    else
        juce::Thread::sleep (juce::jmax (1, (int) period));
}

double FramePacer::waitForNextImage (void* window, bool everyOtherRefresh)
{
    // Every GL window of the process shares one render thread. The first window to need a new
    // refresh waits for it; the others see that the tick has moved on and draw straight away.
    static unsigned tick = 1;
    static double tickTime = 0.0;

    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (now - lastCheck > 1000.0)                    // the window may have moved to another screen
    {
        lookUpScreen (window);
        lastCheck = now;
    }

    const bool othersJustWaited = tick != drawnTick && now - tickTime < 0.6 * period;
    if (! othersJustWaited)
    {
        for (int i = 0; i < (everyOtherRefresh ? 2 : 1); ++i)
            waitForBlank();
        ++tick;
        tickTime = juce::Time::getMillisecondCounterHiRes();
    }
    drawnTick = tick;
    return (everyOtherRefresh ? 2.0 : 1.0) * period * 0.001;
}

#else

FramePacer::FramePacer() = default;
FramePacer::~FramePacer() = default;
void FramePacer::lookUpScreen (void*) {}
void FramePacer::waitForBlank() {}
double FramePacer::waitForNextImage (void*, bool) { return 1.0 / 60.0; }

#endif

} // namespace prisme::gfx
