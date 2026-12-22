#include "PluginEditor.h"

namespace prisme
{

namespace
{
    const juce::Identifier widthProperty { "editorWidth" }, heightProperty { "editorHeight" }, panelProperty { "panelOpen" };

    juce::String noteName (float hz)
    {
        static const char* const names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const auto n = 69.0f + 12.0f * std::log2 (hz / 440.0f);
        const auto k = juce::roundToInt (n);
        const auto cents = juce::roundToInt ((n - (float) k) * 100.0f);
        // Same octave numbering as FL Studio, where middle C is C5.
        return juce::String (names[((k % 12) + 12) % 12]) + juce::String (k / 12) + (cents >= 0 ? " +" : " ") + juce::String (cents);
    }

    juce::String frequencyText (float hz) { return hz < 1000.0f ? juce::String (juce::roundToInt (hz)) + " Hz" : juce::String (hz / 1000.0f, 2) + " kHz"; }
}

//==============================================================================
void Overlay::setMode (int m, bool announce)
{
    mode = m;
    if (announce) announceTime = 2.4f;
    repaint();
}

void Overlay::setCursor (std::optional<juce::Point<int>> c)
{
    const auto wanted = mode == (int) ModeId::spectrum ? c : std::nullopt;
    if (wanted != cursor || wanted)
    {
        cursor = wanted;
        repaint();
    }
}

void Overlay::tick (float seconds)
{
    if (announceTime > 0.0f)
    {
        announceTime = juce::jmax (0.0f, announceTime - seconds);
        if (announceTime < 0.5f) repaint (0, 0, getWidth(), 60);
    }
    if (mode == (int) ModeId::line && (figuresTime -= seconds) <= 0.0f)
    {
        figuresTime = 0.1f;
        repaint (0, getHeight() - 60, getWidth(), 60);
    }
}

void Overlay::paint (juce::Graphics& g)
{
    history.read ((double) history.getEnd(), frame);

    if (mode == (int) ModeId::spectrum) paintSpectrum (g);
    if (mode == (int) ModeId::line)     paintFigures (g);

    if (announceTime > 0.0f)
    {
        const auto& info = kModes[(size_t) mode];
        const auto alpha = juce::jmin (1.0f, announceTime * 2.0f);
        g.setColour (ui::colours::text.withMultipliedAlpha (alpha));
        g.setFont (ui::font (15.0f, true));
        g.drawText (info.name, 18, 12, getWidth() - 120, 20, juce::Justification::centredLeft);
        g.setColour (ui::colours::quiet.withMultipliedAlpha (alpha));
        g.setFont (ui::font (12.5f));
        g.drawText (info.description, 18, 31, getWidth() - 120, 18, juce::Justification::centredLeft);
    }
}

void Overlay::paintSpectrum (juce::Graphics& g)
{
    g.setFont (ui::font (11.0f));
    g.setColour (ui::colours::quiet.withMultipliedAlpha (0.8f));
    static constexpr std::array<std::pair<float, const char*>, 9> marks {{ { 30.0f, "30" }, { 50.0f, "50" }, { 100.0f, "100" }, { 200.0f, "200" }, { 500.0f, "500" },
                                                                           { 1000.0f, "1k" }, { 2000.0f, "2k" }, { 5000.0f, "5k" }, { 10000.0f, "10k" } }};
    for (auto [hz, text] : marks)
        g.drawText (text, juce::roundToInt (hzToSpecNorm (hz) * (float) getWidth()) - 20, getHeight() - 22, 40, 16, juce::Justification::centred);

    if (! cursor || ! getLocalBounds().contains (*cursor))
        return;

    const auto x = cursor->x;
    const auto position = ((float) x + 0.5f) / (float) getWidth();
    const auto hz = kSpecLowHz * std::exp2 (position * kSpecOctaves);
    const auto level = frame.v.spec[(size_t) juce::jlimit (0, kSpecBands - 1, (int) (position * (float) kSpecBands))];
    g.setColour (ui::colours::text.withAlpha (0.25f));
    g.fillRect (x, 0, 1, getHeight() - 30);

    const auto text = frequencyText (hz) + "   " + noteName (hz) + "   " + (level > kFloorDb + 1.0f ? juce::String (level, 1) + " dB" : juce::String ("-inf dB"));
    const auto width = juce::GlyphArrangement::getStringWidthInt (ui::font (12.5f), text) + 20;
    const juce::Rectangle<int> box (x + 10 + width > getWidth() ? x - 10 - width : x + 10, juce::jlimit (56, juce::jmax (56, getHeight() - 90), cursor->y - 30), width, 22);
    g.setColour (ui::colours::panel.withAlpha (0.88f));
    g.fillRoundedRectangle (box.toFloat(), 4.0f);
    g.setColour (ui::colours::text);
    g.setFont (ui::font (12.5f));
    g.drawText (text, box, juce::Justification::centred);
}

void Overlay::paintFigures (juce::Graphics& g)
{
    const auto db = [] (float v) { return v < -90.0f ? juce::String ("-inf") : juce::String (v, 1); };
    const auto& v = frame.v;
    const std::array<std::pair<const char*, juce::String>, 4> figures {{
        { "Peak", db (v.peak) + " dB" },
        { "RMS", db (v.rms) + " dB" },
        { "Crest", juce::String (v.crest, 1) + " dB" },
        { "Correlation", juce::String (v.correlation, 2) } }};

    const auto cell = juce::jmin (130, getWidth() / 4);
    auto x = (getWidth() - 4 * cell) / 2;
    const auto y = getHeight() - 52;
    for (auto& [name, value] : figures)
    {
        g.setColour (ui::colours::quiet.withMultipliedAlpha (0.8f * figuresAlpha));
        g.setFont (ui::font (11.0f));
        g.drawText (name, x, y, cell, 14, juce::Justification::centred);
        g.setColour (ui::colours::text.withMultipliedAlpha (0.85f * figuresAlpha));
        g.setFont (ui::font (13.0f));
        g.drawText (value, x, y + 15, cell, 18, juce::Justification::centred);
        x += cell;
    }
}

//==============================================================================
Editor::Editor (Processor& p)
    : AudioProcessorEditor (p), processor (p), analysis (p.tap), renderer (analysis.getHistory()),
      overlay (p, analysis.getHistory()),
      settingsButton (ui::IconButton::Icon::settings, "Settings", "Settings"),
      freezeButton (ui::IconButton::Icon::freeze, "Freeze", "Freeze the picture"),
      panel (p),
      modeAttachment (*p.state.getParameter (id::mode), [this] (float v)
      {
          const auto m = juce::jlimit (0, kNumModes - 1, juce::roundToInt (v));
          modeBar.setMode (m);
          panel.setMode (m);
          overlay.setMode (m, true);
      }),
      freezeAttachment (p.state, id::freeze, freezeButton)
{
    setLookAndFeel (&lookAndFeel);
    setOpaque (true);

    addAndMakeVisible (overlay);
    addAndMakeVisible (modeBar);
    addAndMakeVisible (freezeButton);
    addAndMakeVisible (settingsButton);
    addChildComponent (panel);

    modeBar.onSelect = [this] (int m) { modeAttachment.setValueAsCompleteGesture ((float) m); };
    freezeButton.setClickingTogglesState (true);
    settingsButton.onClick = [this] { setPanelOpen (! panelOpen); };
    modeAttachment.sendInitialUpdate();
    updateAccent();

    analysis.setSettings (processor.reader.analysisSettings());
    analysis.start();

    context.setRenderer (this);
    context.setPreferredVersion ({ 3, 3 });
    context.setPreferredProfile (juce::OpenGLContext::Profile::core);
    context.setComponentPaintingEnabled (true);
    context.setContinuousRepainting (true);
    context.attachTo (*this);

    // Read first: applying the limits already resizes the window, which stores a size.
    const auto& s = processor.state.state;
    const auto width = (int) s.getProperty (widthProperty, 960), height = (int) s.getProperty (heightProperty, 540);
    const auto panelWasOpen = (bool) s.getProperty (panelProperty, false);
    setResizable (true, true);
    setResizeLimits (420, 260, 5120, 2880);
    setSize (juce::jlimit (420, 5120, width), juce::jlimit (260, 2880, height));
    setPanelOpen (panelWasOpen);

    lastActivity = lastTick = openedAt = juce::Time::getMillisecondCounterHiRes();
    startTimerHz (30);
}

Editor::~Editor()
{
    stopTimer();
    context.detach();          // stops the render thread before anything it uses goes away
    analysis.stop();
    setLookAndFeel (nullptr);
}

juce::Rectangle<int> Editor::pictureArea() const
{
    return getLocalBounds().withTrimmedRight (panelOpen ? ui::SettingsPanel::width : 0);
}

void Editor::setPanelOpen (bool open)
{
    panelOpen = open;
    settingsButton.setToggleState (open, juce::dontSendNotification);
    panel.setVisible (open);
    processor.state.state.setProperty (panelProperty, open, nullptr);
    resized();
}

void Editor::updateAccent()
{
    const auto s = processor.reader.renderSettings();
    const auto rgb = s.palette == kCustomPalette ? s.customColours[1] : kPalettes[(size_t) s.palette].mid;
    if (const auto c = juce::Colour (0xff000000 | rgb); c != ui::getAccent())
    {
        ui::setAccent (c);
        repaint();
    }
}

void Editor::paint (juce::Graphics& g)
{
    // The picture is drawn underneath by OpenGL; painting anything here would cover it.
    if (unsupported)
    {
        g.fillAll (ui::colours::panel);
        g.setColour (ui::colours::text);
        g.setFont (ui::font (14.0f));
        g.drawFittedText ("Prisme needs a graphics driver with OpenGL 3.3. Updating the driver of your graphics card usually fixes this.",
                          getLocalBounds().reduced (40), juce::Justification::centred, 4);
    }
}

void Editor::resized()
{
    const auto area = pictureArea();
    pictureWidth = area.getWidth();
    overlay.setBounds (area);
    panel.setBounds (getLocalBounds().removeFromRight (ui::SettingsPanel::width));
    const auto barWidth = juce::jmin (640, area.getWidth() - 24);
    modeBar.setBounds (area.getX() + (area.getWidth() - barWidth) / 2, area.getBottom() - 32 - 34, barWidth, 32);
    settingsButton.setBounds (area.getRight() - 42, 12, 30, 30);
    freezeButton.setBounds (area.getRight() - 78, 12, 30, 30);

    processor.state.state.setProperty (widthProperty, getWidth(), nullptr);
    processor.state.state.setProperty (heightProperty, getHeight(), nullptr);
}

void Editor::timerCallback()
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto elapsed = (float) juce::jmin (0.2, (now - lastTick) * 0.001);
    lastTick = now;
    showing = isShowing();
    if (const auto* peer = getPeer())
        nativeWindow = peer->getNativeHandle();

    analysis.setSettings (processor.reader.analysisSettings());
    updateAccent();

    // Controls appear with the mouse and leave with it, so the picture is alone most of the time.
    const auto mouse = getMouseXYRelative();
    const auto inside = isMouseOver (true) && getLocalBounds().contains (mouse);
    if (inside && mouse != lastMouse)
        lastActivity = now;
    lastMouse = mouse;
    const auto overControls = modeBar.isMouseOver() || settingsButton.isMouseOver() || freezeButton.isMouseOver() || (panelOpen && panel.isMouseOver (true));
    const auto justOpened = now - openedAt < 3500.0;             // long enough to notice where the controls are
    const auto wanted = overControls || justOpened || (inside && now - lastActivity < 2200.0) ? 1.0f : 0.0f;

    if (! juce::approximatelyEqual (chrome, wanted))
    {
        chrome = wanted > chrome ? juce::jmin (1.0f, chrome + elapsed / 0.12f) : juce::jmax (0.0f, chrome - elapsed / 0.35f);
        for (auto* c : std::initializer_list<juce::Component*> { &modeBar, &settingsButton, &freezeButton })
        {
            c->setAlpha (chrome);
            c->setVisible (chrome > 0.0f);
        }
    }

    const auto free = inside && ! overControls && overlay.getBounds().contains (mouse) && now - lastActivity < 6000.0;
    overlay.setCursor (free ? std::optional (mouse - overlay.getPosition()) : std::nullopt);
    overlay.setFiguresAlpha (1.0f - chrome);         // they share the bottom edge with the mode bar
    overlay.tick (elapsed);
}

//==============================================================================
void Editor::newOpenGLContextCreated()
{
    ready = renderer.init();
    lastFrame = 0;
   #if JUCE_WINDOWS
    context.setSwapInterval (0);          // FramePacer does the waiting
   #endif
    if (! ready)
    {
        unsupported = true;
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<Editor> (this)] { if (safe != nullptr) safe->repaint(); });
    }
}

void Editor::renderOpenGL()
{
    if (! showing)
    {
        juce::Thread::sleep (40);
        return;
    }

    juce::OpenGLHelpers::clear (juce::Colours::black);
    if (! ready)
        return;

    const auto nominal = pacer.waitForNextImage (nativeWindow, processor.reader.halfRate());

    const auto now = juce::Time::getHighResolutionTicks();
    auto dt = lastFrame == 0 ? 0.0 : juce::Time::highResolutionTicksToSeconds (now - lastFrame);
    // The screen shows images at exact intervals even if this thread wakes up a little early or late.
    if (const auto images = std::round (dt / nominal); images >= 1.0 && std::abs (dt - images * nominal) < 0.35 * nominal)
        dt = images * nominal;
    lastFrame = now;

    const auto scale = (float) context.getRenderingScale();
    GLint viewport[4] {};
    juce::gl::glGetIntegerv (juce::gl::GL_VIEWPORT, viewport);
    const auto width = juce::jmin (viewport[2], juce::roundToInt ((float) pictureWidth.load() * scale));
    renderer.render ({ 0, 0, width, viewport[3] }, scale, dt, processor.reader.renderSettings());
    juce::gl::glViewport (0, 0, viewport[2], viewport[3]);
}

void Editor::openGLContextClosing()
{
    renderer.release();
    ready = false;
}

} // namespace prisme
