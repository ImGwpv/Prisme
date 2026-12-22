#include "Style.h"

namespace prisme::ui
{

static std::atomic<juce::uint32> accent { 0xffffd400 };
juce::Colour getAccent()              { return juce::Colour (accent.load()); }
void setAccent (juce::Colour c)       { accent = c.getARGB(); }

LookAndFeel::LookAndFeel()
{
    setColour (juce::Label::textColourId, colours::text);
    setColour (juce::Label::textWhenEditingColourId, juce::Colours::white);
    setColour (juce::Label::backgroundWhenEditingColourId, colours::track);
    setColour (juce::Label::outlineWhenEditingColourId, juce::Colours::transparentBlack);
    setColour (juce::TextEditor::highlightColourId, juce::Colour (0xff3a3f47));
    setColour (juce::TextEditor::highlightedTextColourId, juce::Colours::white);
    setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::ColourSelector::backgroundColourId, colours::panel);
    setColour (juce::ColourSelector::labelTextColourId, colours::text);
}

void LookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider::SliderStyle, juce::Slider& s)
{
    // A hairline that fills with light; it starts from the centre when the range is symmetric.
    const auto cy = (float) y + (float) h * 0.5f;
    const auto left = (float) x, right = (float) (x + w);
    const auto active = s.isMouseOverOrDragging();
    g.setColour (colours::track);
    g.fillRoundedRectangle (left, cy - 1.0f, right - left, 2.0f, 1.0f);

    const auto bipolar = s.getMinimum() < 0.0 && juce::approximatelyEqual (s.getMinimum(), -s.getMaximum());
    const auto from = bipolar ? (left + right) * 0.5f : left;
    g.setColour (getAccent().withMultipliedAlpha (active ? 1.0f : 0.85f));
    g.fillRoundedRectangle (juce::jmin (from, pos), cy - 1.0f, juce::jmax (1.0f, std::abs (pos - from)), 2.0f, 1.0f);

    const auto r = active ? 5.0f : 3.5f;
    g.setColour (active ? juce::Colours::white : colours::text);
    g.fillEllipse (pos - r, cy - r, r * 2.0f, r * 2.0f);
}

void LookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int w, int, bool vertical, int start, int size, bool over, bool down)
{
    if (! vertical)
        return;
    g.setColour (juce::Colour (0xff3a3f47).withMultipliedAlpha (over || down ? 1.0f : 0.6f));
    g.fillRoundedRectangle ((float) x + 2.0f, (float) (y + start), (float) w - 4.0f, (float) size, 1.0f);
}

void LookAndFeel::drawCornerResizer (juce::Graphics& g, int w, int h, bool over, bool dragging)
{
    if (! over && ! dragging)
        return;                                  // the picture stays clean until the corner is reached
    g.setColour (colours::quiet);
    for (int i = 1; i <= 2; ++i)
        g.drawLine ((float) w - 5.0f * (float) i, (float) h - 2.0f, (float) w - 2.0f, (float) h - 5.0f * (float) i, 1.2f);
}

void LookAndFeel::drawCallOutBoxBackground (juce::CallOutBox&, juce::Graphics& g, const juce::Path& path, juce::Image&)
{
    g.setColour (colours::panel);
    g.fillPath (path);
    g.setColour (juce::Colour (0xff2c3036));
    g.strokePath (path, juce::PathStrokeType (1.0f));
}

} // namespace prisme::ui
