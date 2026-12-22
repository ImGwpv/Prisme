#pragma once

#include "PluginProcessor.h"
#include "dsp/AnalysisService.h"
#include "gfx/FramePacer.h"
#include "gfx/Renderer.h"
#include "ui/Controls.h"

namespace prisme
{

/** Text drawn over the picture: axis and cursor in Spectrum, figures in Line, name of a mode just selected. */
class Overlay final : public juce::Component
{
public:
    Overlay (Processor& p, const AnalysisHistory& h) : processor (p), history (h) { setInterceptsMouseClicks (false, false); }
    void setMode (int m, bool announce);
    void setCursor (std::optional<juce::Point<int>>);
    void setFiguresAlpha (float a)          { figuresAlpha = a; }
    void tick (float seconds);
    void paint (juce::Graphics&) override;

private:
    void paintSpectrum (juce::Graphics&);
    void paintFigures (juce::Graphics&);
    Processor& processor;
    const AnalysisHistory& history;
    AnalysisFrame frame;
    int mode = 0;
    float announceTime = 0.0f, figuresTime = 0.0f, figuresAlpha = 1.0f;
    std::optional<juce::Point<int>> cursor;
};

class Editor final : public juce::AudioProcessorEditor, private juce::OpenGLRenderer, private juce::Timer
{
public:
    explicit Editor (Processor&);
    ~Editor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void newOpenGLContextCreated() override;
    void renderOpenGL() override;
    void openGLContextClosing() override;
    void timerCallback() override;

    void setPanelOpen (bool);
    void updateAccent();
    juce::Rectangle<int> pictureArea() const;

    Processor& processor;
    ui::LookAndFeel lookAndFeel;
    AnalysisService analysis;
    gfx::Renderer renderer;

    Overlay overlay;
    ui::ModeBar modeBar;
    ui::IconButton settingsButton, freezeButton;
    ui::SettingsPanel panel;
    juce::TooltipWindow tooltips { this, 700 };
    juce::ParameterAttachment modeAttachment;
    juce::AudioProcessorValueTreeState::ButtonAttachment freezeAttachment;

    float chrome = 1.0f;                       // opacity of the floating controls
    double lastActivity = 0.0, lastTick = 0.0, openedAt = 0.0;
    juce::Point<int> lastMouse;
    bool panelOpen = false;

    // Shared with the render thread.
    std::atomic<int> pictureWidth { 0 };       // logical width left of the settings panel
    std::atomic<void*> nativeWindow { nullptr };
    std::atomic<bool> showing { true }, unsupported { false };
    juce::int64 lastFrame = 0;
    gfx::FramePacer pacer;
    bool ready = false;

    juce::OpenGLContext context;               // last member: detached first

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Editor)
};

} // namespace prisme
