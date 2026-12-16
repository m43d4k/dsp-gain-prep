#include "PluginEditor.h"
#include "PluginProcessor.h"

#include <cmath>
#include <cstdlib>

namespace
{
const juce::Colour background { 0xff171b1d };
const juce::Colour panel { 0xff202629 };
const juce::Colour foreground { 0xffe7eee8 };
const juce::Colour muted { 0xff94a19c };
const juce::Colour accent { 0xffb4e087 };

juce::String gainText(float value)
{
    if (std::abs(value) < 0.05f)
        value = 0.0f;
    return (value > 0.0f ? "+" : "") + juce::String(value, 1) + " dB";
}
}

class GainPrepGainKnob final : public juce::Slider
{
public:
    void mouseDown(const juce::MouseEvent& event) override
    {
        fine = event.mods.isShiftDown();
        // Two pixels per step across the 136 dB range.
        setMouseDragSensitivity(fine ? 2720 : 272);
        juce::Slider::mouseDown(event);
    }

    double snapValue(double attemptedValue, DragMode mode) override
    {
        if (mode != notDragging && std::abs(attemptedValue - getValue()) < 0.00001)
            return getValue();
        const double step = fine && mode != notDragging ? 0.1 : 1.0;
        return juce::jlimit(-100.0, 36.0, std::round(attemptedValue / step) * step);
    }

private:
    bool fine = false;
};

class GainPrepLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    GainPrepLookAndFeel()
    {
        setColour(juce::Label::textColourId, foreground);
        setColour(juce::TextEditor::backgroundColourId, panel);
        setColour(juce::TextEditor::textColourId, foreground);
        setColour(juce::TextEditor::highlightColourId, accent.withAlpha(0.3f));
        setColour(juce::TextButton::buttonColourId, juce::Colour(0xff303a33));
        setColour(juce::TextButton::buttonOnColourId, accent);
        setColour(juce::TextButton::textColourOffId, accent);
        setColour(juce::TextButton::textColourOnId, background);
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float position, float start, float end, juce::Slider&) override
    {
        const auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                                  static_cast<float>(width), static_cast<float>(height)).reduced(9.0f);
        const float radius = juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto centre = bounds.getCentre();
        const float angle = start + position * (end - start);
        juce::Path track;
        track.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, start, end, true);
        g.setColour(juce::Colour(0xff39413e));
        g.strokePath(track, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));
        juce::Path active;
        active.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, start, angle, true);
        g.setColour(accent);
        g.strokePath(active, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved,
                                                juce::PathStrokeType::rounded));
        g.setColour(juce::Colour(0xff2c3437));
        g.fillEllipse(centre.x - radius + 7.0f, centre.y - radius + 7.0f,
                      (radius - 7.0f) * 2.0f, (radius - 7.0f) * 2.0f);
        juce::Path pointer;
        pointer.addRoundedRectangle(-1.5f, -radius + 14.0f, 3.0f, radius * 0.27f, 1.5f);
        g.setColour(foreground);
        g.fillPath(pointer, juce::AffineTransform::rotation(angle).translated(centre.x, centre.y));
    }
};

GainPrepEditor::GainPrepEditor(GainPrepProcessor& owner)
    : AudioProcessorEditor(owner), processor(owner),
      theme(std::make_unique<GainPrepLookAndFeel>()), gain(std::make_unique<GainPrepGainKnob>())
{
    setLookAndFeel(theme.get());
    for (auto* slider : { static_cast<juce::Slider*>(gain.get()), &target })
    {
        slider->setSliderStyle(juce::Slider::RotaryVerticalDrag);
        slider->setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        slider->setRotaryParameters(juce::MathConstants<float>::pi * 1.25f,
                                    juce::MathConstants<float>::pi * 2.75f, true);
        slider->setScrollWheelEnabled(false);
        addAndMakeVisible(*slider);
    }
    gain->setName("Gain");
    target.setName("Target RMS");
    gain->setDoubleClickReturnValue(true, 0.0);
    gainValue.setName("Gain value");
    gainValue.setEditable(true, false, false);
    gainValue.setTooltip("Click to enter dB. Drag the knob to adjust; Shift for 0.1 dB. Double-click the knob to reset.");
    gainValue.onTextChange = [this] { commitGainText(); };
    targetValue.setName("Target RMS value");
    for (auto* label : { &gainValue, &targetValue })
    {
        label->setJustificationType(juce::Justification::centred);
        label->setFont(juce::Font(juce::FontOptions(21.0f)));
        addAndMakeVisible(*label);
    }
    measure.setName("Measure");
    measure.setButtonText("Start");
    measure.setClickingTogglesState(true);
    addAndMakeVisible(measure);
    using State = juce::AudioProcessorValueTreeState;
    gainAttachment = std::make_unique<State::SliderAttachment>(processor.parameters, "gain", *gain);
    targetAttachment = std::make_unique<State::SliderAttachment>(processor.parameters, "target", target);
    measureAttachment = std::make_unique<State::ButtonAttachment>(processor.parameters, "measure", measure);
    lastFailure = processor.getFailureCount();
    setSize(480, 254);
    timerCallback();
    startTimerHz(30);
}

GainPrepEditor::~GainPrepEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void GainPrepEditor::commitGainText()
{
    auto text = gainValue.getText().trim();
    if (text.endsWithIgnoreCase("dB"))
        text = text.dropLastCharacters(2).trimEnd();
    const auto utf8 = text.toStdString();
    char* end = nullptr;
    const double parsed = std::strtod(utf8.c_str(), &end);
    if (end == utf8.c_str() || *end != '\0' || !std::isfinite(parsed))
        return;
    auto* parameter = processor.parameters.getParameter("gain");
    parameter->beginChangeGesture();
    parameter->setValueNotifyingHost(parameter->convertTo0to1(static_cast<float>(juce::jlimit(-100.0, 36.0, parsed))));
    parameter->endChangeGesture();
}

void GainPrepEditor::timerCallback()
{
    const auto previousProgress = progress;
    const auto wasMeasuring = measuring;
    const auto previousFailureUntil = failureUntil;
    progress = processor.getProgress();
    measuring = processor.parameters.getRawParameterValue("measure")->load() > 0.5f;
    const auto failures = processor.getFailureCount();
    if (failures != lastFailure)
    {
        lastFailure = failures;
        failureUntil = juce::Time::getMillisecondCounterHiRes() + 2500.0;
    }
    if (measuring || juce::Time::getMillisecondCounterHiRes() >= failureUntil)
        failureUntil = 0.0;
    if (!gainValue.isBeingEdited())
        gainValue.setText(gainText(processor.parameters.getRawParameterValue("gain")->load()), juce::dontSendNotification);
    const int selection = juce::jlimit(0, 4, juce::roundToInt(processor.parameters.getRawParameterValue("target")->load()));
    targetValue.setText(juce::String(-22 + selection * 2) + " dB", juce::dontSendNotification);
    measure.setButtonText(measuring ? "Cancel" : "Start");
    if (previousProgress != progress || wasMeasuring != measuring || previousFailureUntil != failureUntil)
        repaint();
}

void GainPrepEditor::resized()
{
    gain->setBounds(33, 84, 112, 112);
    target.setBounds(185, 84, 112, 112);
    gainValue.setBounds(24, 189, 130, 30);
    targetValue.setBounds(176, 189, 130, 30);
    measure.setBounds(336, 110, 112, 44);
}

void GainPrepEditor::paint(juce::Graphics& g)
{
    g.fillAll(background);
    g.setColour(foreground);
    g.setFont(juce::Font(juce::FontOptions(22.0f).withStyle("Bold")));
    g.drawText("GainPrep", 24, 14, 180, 34, juce::Justification::centredLeft);
    g.setColour(juce::Colour(0xff30383a));
    g.drawHorizontalLine(57, 24.0f, 456.0f);
    g.setColour(muted);
    g.setFont(juce::Font(juce::FontOptions(13.0f)));
    g.drawText("Gain", 24, 67, 130, 20, juce::Justification::centred);
    g.drawText("Target RMS", 176, 67, 130, 20, juce::Justification::centred);
    g.drawText("Measure", 328, 67, 128, 20, juce::Justification::centred);
    const bool failed = juce::Time::getMillisecondCounterHiRes() < failureUntil;
    g.setColour(failed ? juce::Colour(0xffedb08a) : muted);
    juce::String status = failed ? "Measurement failed" : "";
    if (measuring)
        status = progress > 0.0f ? "Measuring" : "Settling";
    g.drawText(status, 314, 166, 156, 24, juce::Justification::centred);
    g.setColour(panel);
    g.fillRoundedRectangle(24.0f, 235.0f, 432.0f, 3.0f, 1.5f);
    if (measuring && progress > 0.0f)
    {
        g.setColour(accent);
        g.fillRoundedRectangle(24.0f, 235.0f, 432.0f * juce::jlimit(0.0f, 1.0f, progress), 3.0f, 1.5f);
    }
}
