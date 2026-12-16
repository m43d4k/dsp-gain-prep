#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <cstdint>
#include <memory>

class GainPrepProcessor;
class GainPrepLookAndFeel;
class GainPrepGainKnob;

class GainPrepEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit GainPrepEditor(GainPrepProcessor&);
    ~GainPrepEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void commitGainText();

    GainPrepProcessor& processor;
    std::unique_ptr<GainPrepLookAndFeel> theme;
    std::unique_ptr<GainPrepGainKnob> gain;
    juce::Slider target;
    juce::TextButton measure;
    juce::Label gainValue, targetValue;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> gainAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> targetAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> measureAttachment;
    std::uint32_t lastFailure = 0;
    double failureUntil = 0.0;
    float progress = 0.0f;
    bool measuring = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GainPrepEditor)
};
