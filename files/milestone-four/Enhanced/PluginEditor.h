#pragma once
#include "PluginProcessor.h"
#include <vector>
#include "PresetDatabase.h"

class AetherMixAudioProcessorEditor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit AetherMixAudioProcessorEditor(AetherMixAudioProcessor&);
    ~AetherMixAudioProcessorEditor() override = default;
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    void timerCallback() override;
    AetherMixAudioProcessor& processor;
    juce::Label heading, subheading, meters, recommendation;
    juce::TextEditor presetName;
    juce::TextButton savePreset {"Save / Update"}, loadPreset {"Load"}, deletePreset {"Delete"};
    void presetAction(int action);
    juce::TextButton analyze {"Analyze + Apply"};
    std::vector<std::unique_ptr<juce::Slider>> sliders;
    std::vector<std::unique_ptr<juce::Label>> labels;
    using Attachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::vector<std::unique_ptr<Attachment>> attachments;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AetherMixAudioProcessorEditor)
};
