#pragma once
#include <JuceHeader.h>
#include "Parameters.h"
#include "analysis/BandEnergyMeter.h"
#include "analysis/SampleFifo.h"
#include "data/PresetStore.h"
#include "dsp/ChannelStrip.h"
#include <array>
#include <atomic>

class AetherMixAudioProcessor final : public juce::AudioProcessor {
public:
    AetherMixAudioProcessor();
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "AetherMix"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;

    // Message-thread operations used by the editor.
    void applyAssistantSuggestion();
    ParameterValues currentValues() const;
    void applyValues(const ParameterValues&);

    juce::AudioProcessorValueTreeState parameters;

    // Written by the audio thread, read by the editor.
    std::atomic<float> inputRmsDb {-100.0f}, outputRmsDb {-100.0f};
    std::atomic<float> lowEnergy {0.0f}, midEnergy {0.0f}, highEnergy {0.0f};
    SampleFifo<8192> trackSamples, referenceSamples; // mono: processed output, and side-chain input
    std::atomic<bool> referenceConnected {false};

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout();
    StripSettings readSettings() const;

    // Looked up once, so the audio thread never searches for parameters by string.
    std::array<std::atomic<float>*, parameterSpecs.size()> rawValues {};
    ChannelStrip strip;
    BandEnergyMeter bands;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AetherMixAudioProcessor)
};
