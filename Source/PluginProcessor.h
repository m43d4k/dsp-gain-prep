#pragma once

#include "dsp/GainAnalyzer.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <clap-juce-extensions/clap-juce-extensions.h>

class GainPrepProcessor final : public juce::AudioProcessor,
                                public clap_juce_extensions::clap_juce_audio_processor_capabilities,
                                private juce::Timer
{
public:
    GainPrepProcessor();
    ~GainPrepProcessor() override;

    void prepareToPlay(double sampleRate, int) override;
    void releaseResources() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    bool supportsRemoteControls() const noexcept override { return true; }
    uint32_t remoteControlsPageCount() noexcept override { return 1; }
    bool remoteControlsPageFill(uint32_t, juce::String&, uint32_t&, juce::String&,
        std::array<juce::AudioProcessorParameter*, CLAP_REMOTE_CONTROLS_COUNT>&) noexcept override;

    const juce::String getName() const override { return "GainPrep"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    float getProgress() const noexcept { return progress.load(); }
    uint32_t getFailureCount() const noexcept { return failures.load(); }
    juce::AudioProcessorValueTreeState parameters;

private:
    void timerCallback() override;
    void startMeasurement();
    void applyGain(juce::AudioBuffer<float>&, int offset, int count);
    void finishMeasurement();

    juce::RangedAudioParameter* const gain = parameters.getParameter("gain");
    juce::RangedAudioParameter* const target = parameters.getParameter("target");
    juce::RangedAudioParameter* const measure = parameters.getParameter("measure");
    gainprep::GainAnalyzer analyzer;
    juce::SmoothedValue<float> multiplier;
    float lastGainDb = 0;
    std::atomic<float> progress { 0 };
    std::atomic<uint32_t> failures { 0 };
    std::atomic<bool> notifyGain { false }, notifyMeasure { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GainPrepProcessor)
};
