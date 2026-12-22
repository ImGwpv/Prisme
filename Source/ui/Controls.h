#pragma once

#include "../PluginProcessor.h"
#include "Style.h"

namespace prisme::ui
{

/** Rows extend this far beyond the text on both sides, so slider knobs and outlines are never clipped. */
constexpr int kOverhang = 8;

/** Label, editable value and slider for one parameter. */
class ParameterRow final : public juce::Component
{
public:
    static constexpr int height = 34;
    ParameterRow (juce::AudioProcessorValueTreeState&, const juce::String& parameterId, const juce::String& name, const juce::String& help);
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    void showValue();
    juce::RangedAudioParameter& parameter;
    juce::String name;
    juce::Slider slider;
    juce::Label value;
    juce::AudioProcessorValueTreeState::SliderAttachment attachment;
};

class SwitchRow final : public juce::ToggleButton
{
public:
    static constexpr int height = 26;
    SwitchRow (juce::AudioProcessorValueTreeState&, const juce::String& parameterId, const juce::String& name, const juce::String& help);
    void paintButton (juce::Graphics&, bool, bool) override;
private:
    juce::AudioProcessorValueTreeState::ButtonAttachment attachment;
};

class PalettePicker final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit PalettePicker (Processor&);
    static constexpr int height = 86, heightWithCustom = 118;
    int preferredHeight() const          { return isCustom() ? heightWithCustom : height; }
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    std::function<void()> onChange;
private:
    bool isCustom() const;
    juce::Rectangle<int> swatch (int index) const;
    juce::Rectangle<int> well (int index) const;
    int hitSwatch (juce::Point<int>) const;
    Processor& processor;
    int hovered = -1, current = 0;
    juce::ParameterAttachment attachment;
};

/** Everything adjustable, in a scrollable column. */
class SettingsPanel final : public juce::Component
{
public:
    explicit SettingsPanel (Processor&);
    static constexpr int width = 264;
    void setMode (int);
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    struct Content final : public juce::Component
    {
        void paint (juce::Graphics&) override;
        std::vector<std::pair<juce::String, int>> titles;
    };
    void layoutContent();
    Processor& processor;
    juce::Viewport viewport;
    Content content;
    std::unique_ptr<ParameterRow> variation, orbit;
    juce::OwnedArray<ParameterRow> signal, motion, look;
    PalettePicker palette;
    juce::OwnedArray<SwitchRow> switches;
    int mode = -1;
};

/** Row of mode names along the bottom. */
class ModeBar final : public juce::Component
{
public:
    std::function<void (int)> onSelect;
    void setMode (int m)   { mode = m; repaint(); }
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    int at (juce::Point<int>) const;
    int mode = 0, hovered = -1;
};

class IconButton final : public juce::Button
{
public:
    enum class Icon { settings, freeze };
    IconButton (Icon, const juce::String& name, const juce::String& help);
    void paintButton (juce::Graphics&, bool, bool) override;
private:
    Icon icon;
};

} // namespace prisme::ui
