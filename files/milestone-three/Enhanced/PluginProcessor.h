#pragma once
#include <JuceHeader.h>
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
    juce::AudioProcessorValueTreeState parameters;
    std::atomic<float> inputRmsDb {-100.0f}, outputRmsDb {-100.0f}, lowEnergy {0.0f}, midEnergy {0.0f}, highEnergy {0.0f};
    void applyAssistantSuggestion();
private:
    static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout();
    using Filter = juce::dsp::IIR::Filter<float>;
    std::array<Filter, 2> lowFilters, midFilters, highFilters;
    juce::dsp::Compressor<float> compressor;
    juce::dsp::LinkwitzRileyFilter<float> analysisLow, analysisHigh;
    // Scratch storage is allocated in prepareToPlay, never on the audio thread.
    juce::AudioBuffer<float> dryBuffer;
    // Fixed-size per-channel one-pole crossover states: no callback allocations.
    std::array<float, 2> analysisLowState {0.0f, 0.0f};
    std::array<float, 2> analysisHighLowpassState {0.0f, 0.0f};
    float lowSmoothing = 0.0f, highSmoothing = 0.0f;
    double currentSampleRate = 44100.0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AetherMixAudioProcessor)
};
