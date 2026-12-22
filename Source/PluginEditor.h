#pragma once

#include "PluginProcessor.h"

// The window is the browser design, shown in a web view and linked to the parameters.
class DubSirenEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit DubSirenEditor (DubSirenProcessor&);
    ~DubSirenEditor() override;

    void resized() override;
    int getControlParameterIndex (juce::Component&) override;
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff5a0c2d)); }

private:
    void timerCallback() override;
    void showParamMenu (juce::RangedAudioParameter&);
    std::optional<juce::WebBrowserComponent::Resource> getResource (const juce::String& url);

    DubSirenProcessor& proc;

    template <typename Relay> using Named = std::vector<std::pair<juce::String, std::unique_ptr<Relay>>>;
    Named<juce::WebSliderRelay> sliders;
    Named<juce::WebComboBoxRelay> combos;
    Named<juce::WebToggleButtonRelay> toggles;

    juce::WebControlParameterIndexReceiver paramIndex;
    std::unique_ptr<juce::WebBrowserComponent> web;

    std::vector<std::unique_ptr<juce::WebSliderParameterAttachment>> sliderAttachments;
    std::vector<std::unique_ptr<juce::WebComboBoxParameterAttachment>> comboAttachments;
    std::vector<std::unique_ptr<juce::WebToggleButtonParameterAttachment>> toggleAttachments;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DubSirenEditor)
};
