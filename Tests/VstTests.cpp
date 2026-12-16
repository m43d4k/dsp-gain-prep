#include <juce_audio_processors_headless/juce_audio_processors_headless.h>
#include <cmath>
#include <iostream>
#include <numbers>
#include <stdexcept>
#if JUCE_MAC
 #include <CoreFoundation/CoreFoundation.h>
#endif

namespace
{
void require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

juce::AudioProcessorParameter& parameter(juce::AudioPluginInstance& plugin, const char* name)
{
    for (auto* param : plugin.getParameters())
        if (param->getName(64) == name)
            return *param;
    throw std::runtime_error(name);
}

void testLayout(juce::AudioPluginInstance& plugin, int channels)
{
    constexpr int blockSize = 256;
    plugin.setPlayConfigDetails(channels, channels, 48000, blockSize);
    plugin.prepareToPlay(48000, blockSize);
    require(plugin.getTotalNumInputChannels() == channels && plugin.getTotalNumOutputChannels() == channels,
            "Layout mismatch");
    require(plugin.getLatencySamples() == 0, "Unexpected latency");
    auto& gain = parameter(plugin, "Gain");
    auto& target = parameter(plugin, "Target");
    auto& measure = parameter(plugin, "Measure");
    juce::AudioBuffer<float> audio(channels, blockSize);
    juce::MidiBuffer midi;
    auto process = [&] {
        for (int ch = 0; ch < channels; ++ch)
            std::fill_n(audio.getWritePointer(ch), blockSize, 0.25f);
        plugin.processBlock(audio, midi);
    };

    gain.setValueNotifyingHost(100.0f / 136.0f);
    target.setValueNotifyingHost(0.75f);
    process();
    process();
    require(audio.getSample(0, blockSize - 1) == 0.25f, "Unity gain must be transparent");

    gain.setValueNotifyingHost(106.0f / 136.0f);
    process();
    require(audio.getSample(0, 0) > 0.25f && audio.getSample(0, 0) < 0.251f, "Ramp start");
    process();
    require(std::abs(audio.getSample(channels - 1, 223) - 0.25 * std::pow(10., 0.3)) < 1e-5,
            "10 ms ramp end");

    measure.setValueNotifyingHost(1);
    process();
    juce::MemoryBlock state;
    plugin.getStateInformation(state);
    measure.setValueNotifyingHost(0);
    gain.setValueNotifyingHost(0);
    target.setValueNotifyingHost(0);
    process();
    plugin.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    process();
    require(std::abs(gain.getValue() * 136 - 106) < 0.001 && target.getValue() == 0.75f,
            "Gain/Target recall");
    require(measure.getValue() == 0, "Session recall restarted measurement");
    measure.setValueNotifyingHost(1);
    for (int block = 0; block < 1400; ++block)
    {
        for (int i = 0; i < blockSize; ++i)
        {
            const auto phase = 2.0 * std::numbers::pi * (block * blockSize + i) / 48.0;
            const auto sample = static_cast<float>(0.1 * std::sin(phase));
            for (int channel = 0; channel < channels; ++channel)
                audio.setSample(channel, i, sample);
        }
        plugin.processBlock(audio, midi);
    }
    // A -20 dBFS sine at Target -16 should replace the previous +6 dB with +4 dB.
    const auto peak = audio.getMagnitude(0, 0, blockSize);
    require(std::abs(peak - std::pow(10., -16. / 20.)) < 1e-5, "VST3 automatic gain");
   #if JUCE_MAC
    CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.08, false);
    require(measure.getValue() == 0, "VST3 Measure stayed on");
    require(std::abs(gain.getValue() * 136 - 104) < 0.001, "VST3 gain notification");
   #endif
    plugin.releaseResources();
}
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    try
    {
        require(argc == 2, "Pass the VST3 bundle path");
        juce::VST3PluginFormatHeadless format;
        juce::OwnedArray<juce::PluginDescription> descriptions;
        format.findAllTypesForFile(descriptions, argv[1]);
        require(descriptions.size() == 1, "VST3 scan failed");
        juce::String error;
        auto plugin = format.createInstanceFromDescription(*descriptions[0], 48000, 256, error);
        require(plugin != nullptr, error.toRawUTF8());
        testLayout(*plugin, 1);
        testLayout(*plugin, 2);
        std::cout << "VST3 layouts, gain ramp and state recall passed\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
