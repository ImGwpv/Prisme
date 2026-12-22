#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

namespace prisme::ui
{

namespace colours
{
    const juce::Colour panel    { 0xff0b0c0e };
    const juce::Colour hairline { 0xff1e2024 };
    const juce::Colour track    { 0xff24272c };
    const juce::Colour text     { 0xffd9dce1 };
    const juce::Colour quiet    { 0xff858b95 };
}

inline juce::Font font (float height, bool medium = false)
{
    return juce::Font (juce::FontOptions ("Segoe UI", medium ? "Semibold" : "Regular", height));
}

/** Colour shared by every control: the middle of the current palette. */
juce::Colour getAccent();
void setAccent (juce::Colour);

class LookAndFeel final : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();
    void drawLinearSlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int, int, int, int, bool, int, int, bool, bool) override;
    int getDefaultScrollbarWidth() override                { return 6; }
    void drawCornerResizer (juce::Graphics&, int, int, bool, bool) override;
    juce::Font getLabelFont (juce::Label&) override        { return font (12.5f); }
    void drawCallOutBoxBackground (juce::CallOutBox&, juce::Graphics&, const juce::Path&, juce::Image&) override;
};

} // namespace prisme::ui
