#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace prisme
{

using APVTS = juce::AudioProcessorValueTreeState;

APVTS::ParameterLayout createParameterLayout()
{
    APVTS::ParameterLayout layout;

    const auto pid = [] (const juce::String& s) { return juce::ParameterID (s, 1); };
    const auto addFloat = [&] (const juce::String& i, const juce::String& name, float lo, float hi, float def,
                               std::function<juce::String (float, int)> text, std::function<float (const juce::String&)> parse, float centre = 0.0f)
    {
        juce::NormalisableRange<float> range (lo, hi);
        if (centre > 0.0f)
            range.setSkewForCentre (centre);
        layout.add (std::make_unique<juce::AudioParameterFloat> (pid (i), name, range, def,
                    juce::AudioParameterFloatAttributes().withStringFromValueFunction (std::move (text)).withValueFromStringFunction (std::move (parse))));
    };

    const auto plain = [] (const juce::String& s) { return s.replaceCharacter (',', '.').getFloatValue(); };
    const auto fromPercent = [plain] (const juce::String& s) { return plain (s) * 0.01f; };
    const auto signedDb = [] (float v, int) { return (v > 0.05f ? "+" : "") + juce::String (std::abs (v) < 0.05f ? 0.0f : v, 1) + " dB"; };
    const auto percent = [] (float v, int) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; };
    const auto ms = [] (float v, int) { return v < 10.0f ? juce::String (v, 1) + " ms" : juce::String (juce::roundToInt (v)) + " ms"; };

    juce::StringArray modeNames, paletteNames;
    for (auto& m : kModes) modeNames.add (m.name);
    for (auto& p : kPalettes) paletteNames.add (p.name);

    layout.add (std::make_unique<juce::AudioParameterChoice> (pid (id::mode), "Mode", modeNames, 0));
    addFloat (id::sensitivity, "Sensitivity", -24.0f, 24.0f, 0.0f, signedDb, plain);
    addFloat (id::low,  "Low sensitivity",  -12.0f, 12.0f, 0.0f, signedDb, plain);
    addFloat (id::mid,  "Mid sensitivity",  -12.0f, 12.0f, 0.0f, signedDb, plain);
    addFloat (id::high, "High sensitivity", -12.0f, 12.0f, 0.0f, signedDb, plain);
    addFloat (id::tilt, "Tilt", 0.0f, 6.0f, 3.0f, [] (float v, int) { return juce::String (v, 1) + " dB/oct"; }, plain);
    addFloat (id::range, "Range", 36.0f, 96.0f, 66.0f, [] (float v, int) { return juce::String (juce::roundToInt (v)) + " dB"; }, plain);
    addFloat (id::attack, "Attack", 0.5f, 100.0f, 6.0f, ms, plain, 10.0f);
    addFloat (id::release, "Release", 20.0f, 2000.0f, 220.0f, ms, plain, 260.0f);
    addFloat (id::smoothing, "Smoothing", 0.0f, 1.0f, 0.25f, percent, fromPercent);
    addFloat (id::trail, "Trail", 0.0f, 1.0f, 0.40f, percent, fromPercent);
    addFloat (id::intensity, "Motion", 0.0f, 2.0f, 1.0f, percent, fromPercent);
    addFloat (id::glow, "Glow", 0.0f, 2.0f, 1.0f, percent, fromPercent);
    addFloat (id::brightness, "Brightness", 0.1f, 2.0f, 1.0f, percent, fromPercent);
    addFloat (id::opacity, "Opacity", 0.0f, 1.0f, 1.0f, percent, fromPercent);
    layout.add (std::make_unique<juce::AudioParameterChoice> (pid (id::palette), "Palette", paletteNames, 0));
    layout.add (std::make_unique<juce::AudioParameterBool> (pid (id::freeze), "Freeze", false));
    layout.add (std::make_unique<juce::AudioParameterBool> (pid (id::quality), "High quality", true));
    layout.add (std::make_unique<juce::AudioParameterBool> (pid (id::halfRate), "Half frame rate", false));

    for (int m = 0; m < kNumModes; ++m)
    {
        const auto& info = kModes[(size_t) m];
        addFloat (id::variation (m), juce::String (info.name) + " " + juce::String (info.variation).toLowerCase(), 0.0f, 1.0f, info.variationDefault, percent, fromPercent);
    }
    addFloat (id::orbit, "Beam orbit", 0.0f, 1.0f, 0.5f, percent, fromPercent);
    return layout;
}

ParameterReader::ParameterReader (APVTS& s)
{
    const auto raw = [&s] (const juce::String& i) { auto* p = s.getRawParameterValue (i); jassert (p != nullptr); return p; };
    values.mode = raw (id::mode);               values.sensitivity = raw (id::sensitivity);
    values.low = raw (id::low);                 values.mid = raw (id::mid);               values.high = raw (id::high);
    values.tilt = raw (id::tilt);               values.range = raw (id::range);
    values.attack = raw (id::attack);           values.release = raw (id::release);       values.smoothing = raw (id::smoothing);
    values.trail = raw (id::trail);             values.intensity = raw (id::intensity);   values.glow = raw (id::glow);
    values.brightness = raw (id::brightness);   values.opacity = raw (id::opacity);       values.palette = raw (id::palette);
    values.freeze = raw (id::freeze);           values.quality = raw (id::quality);       values.halfRate = raw (id::halfRate);
    values.orbit = raw (id::orbit);
    for (int m = 0; m < kNumModes; ++m)
        values.variation[(size_t) m] = raw (id::variation (m));

    const auto& c = kPalettes[kCustomPalette];
    custom[0] = c.low; custom[1] = c.mid; custom[2] = c.high;
}

RenderSettings ParameterReader::renderSettings() const
{
    RenderSettings r;
    r.mode = (ModeId) juce::jlimit (0, kNumModes - 1, juce::roundToInt (values.mode->load()));
    r.sensitivityDb = *values.sensitivity;
    r.lowDb = *values.low;
    r.midDb = *values.mid;
    r.highDb = *values.high;
    r.tiltDbPerOctave = *values.tilt;
    r.rangeDb = *values.range;
    r.trail = *values.trail;
    r.orbit = *values.orbit;
    r.intensity = *values.intensity;
    r.glow = *values.glow;
    r.brightness = *values.brightness;
    r.opacity = *values.opacity;
    r.palette = juce::jlimit (0, kCustomPalette, juce::roundToInt (values.palette->load()));
    r.freeze = *values.freeze > 0.5f;
    r.highQuality = *values.quality > 0.5f;
    for (size_t m = 0; m < r.variation.size(); ++m) r.variation[m] = *values.variation[m];
    for (size_t c = 0; c < custom.size(); ++c)      r.customColours[c] = custom[c];
    return r;
}

AnalysisSettings ParameterReader::analysisSettings() const
{
    return { *values.attack, *values.release, *values.smoothing };
}

//==============================================================================
Processor::Processor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "Prisme", createParameterLayout()),
      reader (state)
{
}

bool Processor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet();
    return in == l.getMainOutputChannelSet() && (in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono());
}

void Processor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    // The signal passes through untouched: this only takes a copy, and only while the window
    // is open. Offline renders run far faster than real time, so there is nothing to show.
    if (audio.getNumChannels() == 0 || isNonRealtime())
        return;

    const auto* l = audio.getReadPointer (0);
    tap.push (l, audio.getNumChannels() > 1 ? audio.getReadPointer (1) : l, audio.getNumSamples());
}

juce::AudioProcessorEditor* Processor::createEditor() { return new Editor (*this); }

void Processor::setCustomColour (int index, juce::Colour c)
{
    const auto rgb = c.getARGB() & 0xffffff;
    state.state.setProperty ("custom" + juce::String (index), (int) rgb, nullptr);
    reader.setCustomColour (index, rgb);
}

void Processor::pullCustomColours()
{
    for (int i = 0; i < 3; ++i)
        if (const auto name = juce::Identifier ("custom" + juce::String (i)); state.state.hasProperty (name))
            reader.setCustomColour (i, (uint32_t) (int) state.state[name] & 0xffffff);
}

void Processor::getStateInformation (juce::MemoryBlock& block)
{
    if (const auto xml = state.copyState().createXml())
        copyXmlToBinary (*xml, block);
}

void Processor::setStateInformation (const void* data, int size)
{
    if (const auto xml = getXmlFromBinary (data, size); xml != nullptr && xml->hasTagName (state.state.getType()))
    {
        state.replaceState (juce::ValueTree::fromXml (*xml));
        pullCustomColours();
    }
}

} // namespace prisme

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new prisme::Processor(); }
