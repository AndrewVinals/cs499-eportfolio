#pragma once
#include <JuceHeader.h>
#include <array>

// One immutable snapshot of the controls, read once per host callback.
struct StripSettings {
    float inputDb = 0, outputDb = 0, lowDb = 0, midDb = 0, highDb = 0;
    float thresholdDb = -18, ratio = 3, attackMs = 15, releaseMs = 120;
    float drive = 0, wet = 1;
};

// Three fixed-frequency EQ bands. Coefficients are recalculated only when a gain changes.
class Equaliser {
public:
    static constexpr float lowHz = 150.0f, midHz = 1100.0f, highHz = 5500.0f;

    void prepare(double sampleRate);
    void setGains(float lowDb, float midDb, float highDb);
    float processSample(size_t channel, float x) {
        return high[channel].processSample(mid[channel].processSample(low[channel].processSample(x)));
    }

    using Design = juce::dsp::IIR::ArrayCoefficients<float>;
    static auto lowDesign(double sr, float db)  { return Design::makeLowShelf(sr, lowHz, 0.7071f, juce::Decibels::decibelsToGain(db)); }
    static auto midDesign(double sr, float db)  { return Design::makePeakFilter(sr, midHz, 0.85f, juce::Decibels::decibelsToGain(db)); }
    static auto highDesign(double sr, float db) { return Design::makeHighShelf(sr, highHz, 0.7071f, juce::Decibels::decibelsToGain(db)); }

private:
    std::array<juce::dsp::IIR::Filter<float>, 2> low, mid, high;
    std::array<float, 3> currentDb {};
    double rate = 44100.0;
    bool designed = false;
};

// Normalised tanh waveshaper: full scale in stays full scale out.
class Saturator {
public:
    void setDrive(float drive) {
        active = drive > 0.0001f;
        gain = 1.0f + 12.0f * drive;
        normaliser = std::tanh(gain);
    }
    float processSample(float x) const { return active ? std::tanh(gain * x) / normaliser : x; }

private:
    bool active = false;
    float gain = 1.0f, normaliser = 1.0f;
};

// EQ -> saturation -> compression -> wet/dry -> output gain.
// All storage is sized in prepare(); process() never allocates or locks.
class ChannelStrip {
public:
    void prepare(double sampleRate, int maximumBlockSize, const StripSettings&);
    void update(const StripSettings&);
    void process(juce::dsp::AudioBlock<float> stereo); // any length; split into prepared-size chunks

private:
    void processChunk(juce::dsp::AudioBlock<float>);

    Equaliser equaliser;
    Saturator saturator;
    juce::dsp::Compressor<float> compressor;
    juce::AudioBuffer<float> dry;
    juce::SmoothedValue<float> inputGain, outputGain, wetMix;
    StripSettings current;
};
