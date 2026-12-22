#include "Controls.h"

namespace prisme::ui
{

ParameterRow::ParameterRow (juce::AudioProcessorValueTreeState& state, const juce::String& pid, const juce::String& n, const juce::String& help)
    : parameter (*state.getParameter (pid)), name (n), attachment (state, pid, slider)
{
    slider.setSliderStyle (juce::Slider::LinearHorizontal);
    slider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    slider.setDoubleClickReturnValue (true, parameter.convertFrom0to1 (parameter.getDefaultValue()));
    slider.setVelocityModeParameters (0.4, 1, 0.0, true, juce::ModifierKeys::shiftModifier);      // Shift: fine adjustment
    slider.setTitle (n);
    slider.setTooltip (help);
    slider.setScrollWheelEnabled (false);             // the wheel scrolls the panel
    slider.onValueChange = [this] { showValue(); };
    addAndMakeVisible (slider);

    value.setJustificationType (juce::Justification::centredRight);
    value.setEditable (true, false, true);
    value.setTitle (n + " value");
    value.setBorderSize ({ 0, 2, 0, 0 });
    value.onTextChange = [this]
    {
        slider.setValue (parameter.convertFrom0to1 (parameter.getValueForText (value.getText())), juce::sendNotificationSync);
        showValue();
    };
    addAndMakeVisible (value);
    showValue();
}

void ParameterRow::showValue()
{
    value.setText (parameter.getText (parameter.convertTo0to1 ((float) slider.getValue()), 32), juce::dontSendNotification);
}

void ParameterRow::paint (juce::Graphics& g)
{
    g.setColour (colours::quiet);
    g.setFont (font (12.5f));
    g.drawText (name, kOverhang, 0, getWidth() / 2, 18, juce::Justification::centredLeft);
}

void ParameterRow::resized()
{
    value.setBounds (getWidth() / 2, 0, getWidth() - getWidth() / 2 - kOverhang + 2, 18);
    slider.setBounds (0, 16, getWidth(), 14);
}

//==============================================================================
SwitchRow::SwitchRow (juce::AudioProcessorValueTreeState& state, const juce::String& pid, const juce::String& n, const juce::String& help)
    : juce::ToggleButton (n), attachment (state, pid, *this)
{
    setTooltip (help);
}

void SwitchRow::paintButton (juce::Graphics& g, bool over, bool)
{
    g.setColour (over ? colours::text : colours::quiet);
    g.setFont (font (12.5f));
    g.drawText (getButtonText(), getLocalBounds(), juce::Justification::centredLeft);
    const juce::Rectangle<float> track ((float) getWidth() - 26.0f, (float) getHeight() * 0.5f - 7.0f, 26.0f, 14.0f);
    g.setColour (getToggleState() ? getAccent().withMultipliedAlpha (0.9f) : colours::track);
    g.fillRoundedRectangle (track, 7.0f);
    g.setColour (getToggleState() ? colours::panel : colours::quiet);
    g.fillEllipse (getToggleState() ? track.getRight() - 12.0f : track.getX() + 2.0f, track.getY() + 2.0f, 10.0f, 10.0f);
}

//==============================================================================
PalettePicker::PalettePicker (Processor& p)
    : processor (p),
      attachment (*p.state.getParameter (id::palette), [this] (float v)
      {
          current = juce::roundToInt (v);
          repaint();
          if (onChange) onChange();
      })
{
    attachment.sendInitialUpdate();
}

bool PalettePicker::isCustom() const { return current == kCustomPalette; }

juce::Rectangle<int> PalettePicker::swatch (int i) const
{
    const auto w = (getWidth() - 2 * kOverhang - 4 * 8) / 5;
    return { kOverhang + (i % 5) * (w + 8), 4 + (i / 5) * 30, w, 22 };
}

juce::Rectangle<int> PalettePicker::well (int i) const
{
    const auto w = (getWidth() - 2 * kOverhang - 2 * 8) / 3;
    return { kOverhang + i * (w + 8), height, w, 22 };
}

int PalettePicker::hitSwatch (juce::Point<int> p) const
{
    for (int i = 0; i < (int) kPalettes.size(); ++i)
        if (swatch (i).expanded (4).contains (p)) return i;
    return -1;
}

void PalettePicker::paint (juce::Graphics& g)
{
    for (int i = 0; i < (int) kPalettes.size(); ++i)
    {
        const auto r = swatch (i).toFloat();
        const auto& p = kPalettes[(size_t) i];
        const auto colour = [&] (int k)
        {
            const auto fixed = k == 0 ? p.low : k == 1 ? p.mid : p.high;
            return juce::Colour (0xff000000 | (i == kCustomPalette ? processor.reader.getCustomColour (k) : fixed));
        };
        juce::ColourGradient grad (colour (0), r.getX(), 0, colour (2), r.getRight(), 0, false);
        grad.addColour (0.5, colour (1));
        g.setGradientFill (grad);
        g.setOpacity (i == current || i == hovered ? 1.0f : 0.62f);
        g.fillRoundedRectangle (r, 4.0f);
        if (i == current)
        {
            g.setColour (juce::Colours::white);
            g.drawRoundedRectangle (r.expanded (2.5f), 6.0f, 1.2f);
        }
    }

    g.setColour (colours::quiet);
    g.setFont (font (12.0f));
    g.drawText (kPalettes[(size_t) (hovered >= 0 ? hovered : current)].name, kOverhang, 62, getWidth(), 16, juce::Justification::centredLeft);

    if (isCustom())
    {
        static const char* const names[] { "Low", "Mid", "High" };
        for (int i = 0; i < 3; ++i)
        {
            const auto c = juce::Colour (0xff000000 | processor.reader.getCustomColour (i));
            g.setColour (c);
            g.fillRoundedRectangle (well (i).toFloat(), 4.0f);
            g.setColour (c.getPerceivedBrightness() > 0.55f ? juce::Colours::black : juce::Colours::white);
            g.setFont (font (11.5f, true));
            g.drawText (names[i], well (i), juce::Justification::centred);
        }
    }
}

namespace
{
    struct ColourEditor final : public juce::ColourSelector, private juce::ChangeListener
    {
        ColourEditor (juce::Colour c, std::function<void (juce::Colour)> f)
            : ColourSelector (showColourAtTop | editableColour | showColourspace, 4, 8), callback (std::move (f))
        {
            setCurrentColour (c, juce::dontSendNotification);
            setSize (220, 230);
            addChangeListener (this);
        }
        ~ColourEditor() override                                    { removeChangeListener (this); }
        void changeListenerCallback (juce::ChangeBroadcaster*) override { callback (getCurrentColour()); }
        std::function<void (juce::Colour)> callback;
    };
}

void PalettePicker::mouseUp (const juce::MouseEvent& e)
{
    if (const auto i = hitSwatch (e.getPosition()); i >= 0)
        attachment.setValueAsCompleteGesture ((float) i);
    else if (isCustom())
        for (int k = 0; k < 3; ++k)
            if (well (k).contains (e.getPosition()))
                if (auto* top = findParentComponentOfClass<juce::AudioProcessorEditor>())
                    juce::CallOutBox::launchAsynchronously (
                        std::make_unique<ColourEditor> (juce::Colour (0xff000000 | processor.reader.getCustomColour (k)),
                            [safe = juce::Component::SafePointer<PalettePicker> (this), k] (juce::Colour c)
                            {
                                if (safe == nullptr) return;
                                safe->processor.setCustomColour (k, c);
                                safe->repaint();
                                if (safe->onChange) safe->onChange();
                            }),
                        top->getLocalArea (this, well (k)), top);
}

void PalettePicker::mouseMove (const juce::MouseEvent& e)
{
    if (const auto h = hitSwatch (e.getPosition()); h != hovered) { hovered = h; repaint(); }
}

void PalettePicker::mouseExit (const juce::MouseEvent&) { hovered = -1; repaint(); }

//==============================================================================
SettingsPanel::SettingsPanel (Processor& p) : processor (p), palette (p)
{
    const auto add = [&] (juce::OwnedArray<ParameterRow>& group, const char* pid, const char* name, const char* help)
    {
        content.addAndMakeVisible (group.add (new ParameterRow (p.state, pid, name, help)));
    };

    add (signal, id::sensitivity, "Sensitivity", "Gain applied before drawing. The sound itself is never changed.");
    add (signal, id::low,  "Low",  "Extra sensitivity below about 200 Hz");
    add (signal, id::mid,  "Mid",  "Extra sensitivity between about 200 Hz and 3 kHz");
    add (signal, id::high, "High", "Extra sensitivity above about 3 kHz");
    add (signal, id::tilt, "Tilt", "Raises the highs so that a balanced mix looks level");
    add (signal, id::range, "Range", "Quietest level still visible");
    add (motion, id::attack, "Attack", "How fast the picture rises with the sound");
    add (motion, id::release, "Release", "How fast it falls back");
    add (motion, id::smoothing, "Smoothing", "Averages neighbouring frequencies");
    add (motion, id::trail, "Trail", "Afterglow of Beam, lifetime of the dye in Fluid");
    add (motion, id::intensity, "Motion", "Size of the movements");
    add (look, id::glow, "Glow", "Halo around bright areas");
    add (look, id::brightness, "Brightness", "Exposure of the picture");
    add (look, id::opacity, "Opacity", "Fades the picture into the background");

    content.addAndMakeVisible (palette);
    palette.onChange = [this] { layoutContent(); };
    content.addAndMakeVisible (switches.add (new SwitchRow (p.state, id::quality, "High quality", "Finer fluid and more sand grains. Turn off on a modest graphics card.")));
    content.addAndMakeVisible (switches.add (new SwitchRow (p.state, id::halfRate, "Half frame rate", "Draws every other screen refresh to save power")));

    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
}

void SettingsPanel::setMode (int m)
{
    if (m == mode)
        return;
    mode = m;
    const auto& info = kModes[(size_t) m];
    variation = std::make_unique<ParameterRow> (processor.state, id::variation (m), info.variation, info.description);
    content.addAndMakeVisible (*variation);
    orbit = nullptr;
    if (m == (int) ModeId::beam)
    {
        orbit = std::make_unique<ParameterRow> (processor.state, id::orbit, "Orbit", "How much the camera travels around the beam. At 0 it stays in front.");
        content.addAndMakeVisible (*orbit);
    }
    layoutContent();
}

void SettingsPanel::layoutContent()
{
    constexpr int margin = 20;
    const auto w = width - 2 * margin;
    int y = 14;
    content.titles.clear();

    const auto title = [&] (const juce::String& t) { content.titles.push_back ({ t, y }); y += 26; };
    const auto rows = [&] (juce::OwnedArray<ParameterRow>& group)
    {
        for (auto* r : group) { r->setBounds (margin - kOverhang, y, w + 2 * kOverhang, ParameterRow::height); y += ParameterRow::height; }
        y += 14;
    };

    if (variation != nullptr)
    {
        title (kModes[(size_t) mode].name);
        variation->setBounds (margin - kOverhang, y, w + 2 * kOverhang, ParameterRow::height);
        y += ParameterRow::height;
        if (orbit != nullptr)
        {
            orbit->setBounds (margin - kOverhang, y, w + 2 * kOverhang, ParameterRow::height);
            y += ParameterRow::height;
        }
        y += 14;
    }
    title ("Colour");
    palette.setBounds (margin - kOverhang, y, w + 2 * kOverhang, palette.preferredHeight());
    y += palette.preferredHeight() + 8;
    title ("Look");    rows (look);
    title ("Motion");  rows (motion);
    title ("Signal");  rows (signal);
    title ("Performance");
    for (auto* s : switches) { s->setBounds (margin, y, w, SwitchRow::height); y += SwitchRow::height; }

    content.setSize (width, y + 18);
    content.repaint();
}

void SettingsPanel::Content::paint (juce::Graphics& g)
{
    g.setColour (colours::text);
    g.setFont (font (13.0f, true));
    for (auto& [text, y] : titles)
        g.drawText (text, 20, y, getWidth() - 40, 18, juce::Justification::centredLeft);
}

void SettingsPanel::paint (juce::Graphics& g)
{
    g.fillAll (colours::panel);
    g.setColour (colours::hairline);
    g.fillRect (0, 0, 1, getHeight());
}

void SettingsPanel::resized() { viewport.setBounds (getLocalBounds().withTrimmedLeft (1)); }

//==============================================================================
int ModeBar::at (juce::Point<int> p) const
{
    return getLocalBounds().contains (p) ? juce::jlimit (0, kNumModes - 1, p.x * kNumModes / juce::jmax (1, getWidth())) : -1;
}

void ModeBar::paint (juce::Graphics& g)
{
    g.setColour (colours::panel.withAlpha (0.86f));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), (float) getHeight() * 0.5f);

    const auto cell = (float) getWidth() / (float) kNumModes;
    for (int i = 0; i < kNumModes; ++i)
    {
        const juce::Rectangle<float> r ((float) i * cell, 0.0f, cell, (float) getHeight());
        const auto active = i == mode;
        g.setColour (active ? getAccent() : i == hovered ? colours::text : colours::quiet);
        g.setFont (font (juce::jmin (13.0f, cell * 0.2f), active));
        g.drawText (kModes[(size_t) i].name, r, juce::Justification::centred);
    }
}

void ModeBar::mouseMove (const juce::MouseEvent& e)   { if (const auto h = at (e.getPosition()); h != hovered) { hovered = h; repaint(); } }
void ModeBar::mouseExit (const juce::MouseEvent&)     { hovered = -1; repaint(); }
void ModeBar::mouseDown (const juce::MouseEvent& e)   { if (const auto i = at (e.getPosition()); i >= 0 && onSelect) onSelect (i); }

//==============================================================================
IconButton::IconButton (Icon i, const juce::String& n, const juce::String& help) : juce::Button (n), icon (i)
{
    setTitle (n);
    setTooltip (help);
}

void IconButton::paintButton (juce::Graphics& g, bool over, bool)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour (colours::panel.withAlpha (0.86f));
    g.fillEllipse (b.reduced (1.0f));
    g.setColour (getToggleState() ? getAccent() : over ? colours::text : colours::quiet);
    const auto c = b.getCentre();

    if (icon == Icon::freeze)
    {
        if (getToggleState())
        {
            juce::Path play;
            play.addTriangle (c.x - 3.5f, c.y - 5.5f, c.x - 3.5f, c.y + 5.5f, c.x + 6.0f, c.y);
            g.fillPath (play);
        }
        else
        {
            g.fillRoundedRectangle (c.x - 4.5f, c.y - 5.0f, 3.0f, 10.0f, 1.0f);
            g.fillRoundedRectangle (c.x + 1.5f, c.y - 5.0f, 3.0f, 10.0f, 1.0f);
        }
        return;
    }

    static constexpr std::array<float, 3> knobs { 3.0f, -3.5f, 1.0f };
    for (int i = 0; i < 3; ++i)
    {
        const auto y = c.y + (float) (i - 1) * 4.5f;
        g.fillRoundedRectangle (c.x - 7.0f, y - 0.6f, 14.0f, 1.2f, 0.6f);
        g.fillEllipse (c.x + knobs[(size_t) i] - 1.9f, y - 1.9f, 3.8f, 3.8f);
    }
}

} // namespace prisme::ui
