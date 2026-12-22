#pragma once

namespace prisme::gfx
{

/** Makes the render thread sleep until the screen showing the window starts a new refresh.

    Letting the driver block inside SwapBuffers is simpler, but several drivers wait by
    spinning. Waiting for the vertical blank through DXGI is a real sleep; the desktop
    compositor guarantees that there is no tearing. */
class FramePacer
{
public:
    FramePacer();
    ~FramePacer();

    /** Returns the nominal duration of an image, in seconds. */
    double waitForNextImage (void* nativeWindow, bool everyOtherRefresh);

private:
    void lookUpScreen (void* nativeWindow);
    void waitForBlank();

    void* output = nullptr;            // IDXGIOutput of the current screen, if it has one
    void* monitor = nullptr;
    void* timer = nullptr;
    double period = 1000.0 / 60.0, lastCheck = -1.0e9;
    unsigned drawnTick = 0;

    FramePacer (const FramePacer&) = delete;
    FramePacer& operator= (const FramePacer&) = delete;
};

} // namespace prisme::gfx
