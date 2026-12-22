#pragma once

#include "AnalysisHistory.h"
#include "Analyzer.h"
#include "AudioTap.h"

namespace prisme
{

/** Runs the analyser on its own thread, between the audio thread (AudioTap) and the
    renderer (AnalysisHistory). Only alive while an editor is open. */
class AnalysisService final : private juce::Thread
{
public:
    explicit AnalysisService (AudioTap&);
    ~AnalysisService() override;

    void start();
    void stop();

    void setSettings (const AnalysisSettings&);
    const AnalysisHistory& getHistory() const noexcept   { return history; }

private:
    void run() override;
    void analyseHop();

    AudioTap& tap;
    AnalysisHistory history;
    Analyzer analyzer;
    std::atomic<float> attackMs { 6.0f }, releaseMs { 220.0f }, smoothing { 0.25f };
    std::array<std::vector<float>, AnalysisHistory::numChannels> hopData;
};

} // namespace prisme
