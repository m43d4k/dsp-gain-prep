#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
using State = juce::AudioProcessorValueTreeState;

State::ParameterLayout makeParameters()
{
    // Fused multiply-add can otherwise turn the normalised unity value into -0.000002 dB.
    const juce::NormalisableRange<float> gainRange {
        -100.0f, 36.0f,
        [](float low, float high, float value) {
            return value == -low / (high - low) ? 0.0f : low + value * (high - low);
        },
        [](float low, float high, float db) { return (db - low) / (high - low); }
    };
    const auto attributes = juce::AudioParameterFloatAttributes()
        .withLabel("dB")
        .withStringFromValueFunction([](float value, int) { return juce::String(value, 1) + " dB"; })
        .withValueFromStringFunction([](const juce::String& text) { return text.getFloatValue(); });

    return State::ParameterLayout {
        std::make_unique<juce::AudioParameterFloat>(juce::ParameterID("gain", 1), "Gain",
            gainRange, 0.0f, attributes),
        std::make_unique<juce::AudioParameterChoice>(juce::ParameterID("target", 1), "Target",
            juce::StringArray { "-22 dB", "-20 dB", "-18 dB", "-16 dB", "-14 dB" }, 2),
        std::make_unique<juce::AudioParameterBool>(juce::ParameterID("measure", 1), "Measure", false)
    };
}

float valueOf(const juce::RangedAudioParameter& parameter)
{
    return parameter.convertFrom0to1(parameter.getValue());
}
}

GainPrepProcessor::GainPrepProcessor()
    : AudioProcessor(BusesProperties()
        .withInput("Input", juce::AudioChannelSet::stereo(), true)
        .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "GainPrep", makeParameters())
{
    startTimerHz(30);
}

GainPrepProcessor::~GainPrepProcessor()
{
    stopTimer();
}

bool GainPrepProcessor::isBusesLayoutSupported(const BusesLayout& layout) const
{
    const auto input = layout.getMainInputChannelSet();
    return (input == juce::AudioChannelSet::mono() || input == juce::AudioChannelSet::stereo())
        && input == layout.getMainOutputChannelSet();
}

bool GainPrepProcessor::remoteControlsPageFill(uint32_t index, juce::String& section,
    uint32_t& id, juce::String& name,
    std::array<juce::AudioProcessorParameter*, CLAP_REMOTE_CONTROLS_COUNT>& slots) noexcept
{
    if (index != 0)
        return false;

    section = "Main";
    name = "GainPrep";
    id = 1;
    slots = { gain, target, measure };
    return true;
}

void GainPrepProcessor::prepareToPlay(double rate, int)
{
    analyzer.prepare(rate);
    progress = 0;
    lastGainDb = valueOf(*gain);
    multiplier.reset(rate, 0.010);
    multiplier.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(lastGainDb, -120.0f));
}

void GainPrepProcessor::releaseResources()
{
    if (analyzer.isActive())
    {
        analyzer.cancel();
        progress = 0;
        measure->setValue(0);
        notifyMeasure = true;
    }
}

void GainPrepProcessor::startMeasurement()
{
    double bpm = 0;
    int numerator = 0, denominator = 0;
    if (auto* playhead = getPlayHead())
    {
        if (auto position = playhead->getPosition())
        {
            bpm = position->getBpm().orFallback(0.0);
            if (auto signature = position->getTimeSignature())
            {
                numerator = signature->numerator;
                denominator = signature->denominator;
            }
        }
    }
    analyzer.start(-22.0 + 2.0 * valueOf(*target), bpm, numerator, denominator);
}

void GainPrepProcessor::applyGain(juce::AudioBuffer<float>& buffer, int offset, int count)
{
    const auto db = valueOf(*gain);
    if (lastGainDb != db)
    {
        multiplier.setTargetValue(juce::Decibels::decibelsToGain(db, -120.0f));
        lastGainDb = db;
    }

    if (!multiplier.isSmoothing() && multiplier.getCurrentValue() == 1.0f)
        return;
    auto* const* data = buffer.getArrayOfWritePointers();
    const int end = offset + count;
    while (offset < end && multiplier.isSmoothing())
    {
        const float factor = multiplier.getNextValue();
        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
            data[channel][offset] *= factor;
        ++offset;
    }
    if (offset < end && multiplier.getCurrentValue() != 1.0f)
        buffer.applyGain(offset, end - offset, multiplier.getCurrentValue());
}

void GainPrepProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const int count = buffer.getNumSamples();
    if (count == 0 || buffer.getNumChannels() == 0)
        return;

    if (measure->getValue() < 0.5f)
    {
        if (analyzer.isActive())
        {
            analyzer.cancel();
            progress = 0;
        }
        applyGain(buffer, 0, count);
        return;
    }

    juce::ScopedNoDenormals noDenormals;
    if (!analyzer.isActive())
        startMeasurement();

    const auto* right = buffer.getNumChannels() == 2 ? buffer.getReadPointer(1) : nullptr;
    const int used = analyzer.processBlock(buffer.getReadPointer(0), right, count);
    progress = analyzer.progress();
    applyGain(buffer, 0, used);

    if (!analyzer.isActive())
    {
        finishMeasurement();
        applyGain(buffer, used, count - used);
    }
}

void GainPrepProcessor::finishMeasurement()
{
    // Apply at the exact sample boundary. Host callbacks belong on the message thread.
    if (auto result = analyzer.result())
    {
        gain->setValue(gain->convertTo0to1(static_cast<float>(*result)));
        notifyGain = true;
    }
    else
        ++failures;

    measure->setValue(0);
    notifyMeasure = true;
}

void GainPrepProcessor::timerCallback()
{
    // Publish the current parameter value so a newer host edit always wins.
    if (notifyGain.exchange(false))
        gain->sendValueChangedMessageToListeners(gain->getValue());
    if (notifyMeasure.exchange(false))
        measure->sendValueChangedMessageToListeners(measure->getValue());
}

void GainPrepProcessor::getStateInformation(juce::MemoryBlock& data)
{
    // A running measurement is transient and must never start on preset load.
    juce::XmlElement state("GainPrep");
    state.setAttribute("gain", valueOf(*gain));
    state.setAttribute("target", juce::roundToInt(valueOf(*target)));
    copyXmlToBinary(state, data);
}

void GainPrepProcessor::setStateInformation(const void* data, int size)
{
    auto state = getXmlFromBinary(data, size);
    if (!state || !state->hasTagName("GainPrep"))
        return;
    const double db = state->getDoubleAttribute("gain", -101.0);
    const int selection = state->getIntAttribute("target", -1);
    if (!std::isfinite(db) || db < -100 || db > 36 || selection < 0 || selection > 4)
        return;

    measure->setValueNotifyingHost(0);
    gain->setValueNotifyingHost(gain->convertTo0to1(static_cast<float>(db)));
    target->setValueNotifyingHost(target->convertTo0to1(static_cast<float>(selection)));
}

juce::AudioProcessorEditor* GainPrepProcessor::createEditor()
{
    return new GainPrepEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new GainPrepProcessor();
}
