#pragma once
#include "PluginProcessor.h"
#include "analysis/SpectrumAnalyser.h"
#include <vector>

class AetherMixAudioProcessorEditor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit AetherMixAudioProcessorEditor(AetherMixAudioProcessor&,
                                           juce::File presetDatabase = defaultPresetDatabase());
    ~AetherMixAudioProcessorEditor() override = default;
    void paint(juce::Graphics&) override;
    void resized() override;

    static juce::File defaultPresetDatabase();
    static std::optional<ParameterValues> decodeLegacyPreset(const std::string& xml);

private:
    void timerCallback() override;
    void buildControls();
    void buildPresetBar();
    void drawGraph(juce::Graphics&) const;

    void savePreset();
    void loadPreset();
    void confirmDeletePreset();
    void logAnalysis();
    void refreshPresetList();
    PresetStore& store();                              // opened on first use
    template <typename Action> void guarded(Action&&); // shows database and validation errors to the user
    std::string presetName() const { return presetBox.getText().trim().toStdString(); }
    void showStatus(const juce::String& s) { status.setText(s, juce::dontSendNotification); }

    AetherMixAudioProcessor& audioProcessor;
    juce::File databaseFile;
    std::unique_ptr<PresetStore> presetStore;
    SpectrumAnalyser trackSpectrum, referenceSpectrum;
    MaskingReport masking;

    juce::Label heading, subheading, meters, overlap, status;
    juce::ComboBox presetBox;
    juce::TextButton saveButton {"Save"}, loadButton {"Load"}, deleteButton {"Delete"};
    juce::TextButton analyze {"Analyze + Apply"}, logButton {"Log Analysis"};
    std::vector<std::unique_ptr<juce::Slider>> sliders;
    std::vector<std::unique_ptr<juce::Label>> labels;
    using Attachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::vector<std::unique_ptr<Attachment>> attachments; // after sliders: destroyed first
    juce::Rectangle<int> graphPanel, controlPanel;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AetherMixAudioProcessorEditor)
};
