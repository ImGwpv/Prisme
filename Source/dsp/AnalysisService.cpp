#include "AnalysisService.h"

namespace prisme
{

AnalysisService::AnalysisService (AudioTap& t) : juce::Thread ("Prisme analysis"), tap (t)
{
    for (auto& c : hopData)
        c.assign (1024, 0.0f);
}

AnalysisService::~AnalysisService() { stop(); }

void AnalysisService::start()
{
    if (isThreadRunning())
        return;

    tap.discardAll();
    tap.setActive (true);
    startThread (Priority::normal);
}

void AnalysisService::stop()
{
    tap.setActive (false);
    stopThread (2000);
}

void AnalysisService::setSettings (const AnalysisSettings& s)
{
    attackMs = s.attackMs;
    releaseMs = s.releaseMs;
    smoothing = s.smoothing;
}

void AnalysisService::analyseHop()
{
    AnalysisFrame frame;
    std::array<float*, kBands> bands;
    for (size_t b = 0; b < bands.size(); ++b)
        bands[b] = hopData[AnalysisHistory::firstBand + b].data();

    analyzer.processHop (hopData[0].data(), hopData[1].data(), frame, bands.data());

    std::array<const float*, AnalysisHistory::numChannels> channels;
    for (size_t c = 0; c < channels.size(); ++c)
        channels[c] = hopData[c].data();
    history.push (frame, channels.data(), analyzer.getHopSize());
}

void AnalysisService::run()
{
    const juce::ScopedNoDenormals noDenormals;
    double preparedRate = 0.0;
    auto lastAudio = juce::Time::getMillisecondCounterHiRes();
    auto silenceClock = lastAudio;

    while (! threadShouldExit())
    {
        if (const auto rate = tap.getSampleRate(); ! juce::exactlyEqual (rate, preparedRate))
        {
            analyzer.prepare (rate);
            history.setSampleRate (rate);
            preparedRate = rate;
        }

        analyzer.setSettings ({ attackMs, releaseMs, smoothing });

        const auto hop = analyzer.getHopSize();
        const auto now = juce::Time::getMillisecondCounterHiRes();
        const auto hopMs = 1000.0 * hop / analyzer.getSampleRate();

        if (tap.available() >= hop)
        {
            while (tap.available() >= hop && ! threadShouldExit())
            {
                tap.pop (hopData[0].data(), hopData[1].data(), hop);
                analyseHop();
            }
            lastAudio = silenceClock = now;
        }
        else if (now - lastAudio > 250.0)
        {
            // The host stopped calling us (transport stopped, plugin suspended). That is
            // silence, and the picture must settle instead of freezing on the last frame.
            if (now - silenceClock > 250.0)
                silenceClock = now - hopMs;

            while (now - silenceClock >= hopMs)
            {
                std::fill_n (hopData[0].begin(), hop, 0.0f);
                std::fill_n (hopData[1].begin(), hop, 0.0f);
                analyseHop();
                silenceClock += hopMs;
            }
        }

        // Polling keeps the audio thread free of any wake-up system call.
        wait (2);
    }
}

} // namespace prisme
