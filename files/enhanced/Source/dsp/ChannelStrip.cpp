#include "ChannelStrip.h"

void Equaliser::prepare(double sampleRate) {
    rate = sampleRate;
    designed = false;
    setGains(0.0f, 0.0f, 0.0f);
    // Reset after the second-order design is in place so the filters size their state here,
    // not on the first audio callback.
    const juce::dsp::ProcessSpec mono {sampleRate, 1, 1};
    for (auto* bank : {&low, &mid, &high})
        for (auto& filter : *bank) { filter.prepare(mono); filter.reset(); }
}

void Equaliser::setGains(float lowDb, float midDb, float highDb) {
    const std::array<float, 3> wanted {lowDb, midDb, highDb};
    if (designed && wanted == currentDb) return;
    currentDb = wanted;
    designed = true;
    // ArrayCoefficients returns a std::array, and assigning it reuses the filter's storage,
    // unlike Coefficients::make... which creates a new heap object on every call.
    const auto l = lowDesign(rate, lowDb), m = midDesign(rate, midDb), h = highDesign(rate, highDb);
    for (size_t c = 0; c < 2; ++c) {
        *low[c].coefficients = l;
        *mid[c].coefficients = m;
        *high[c].coefficients = h;
    }
}

void ChannelStrip::prepare(double sampleRate, int maximumBlockSize, const StripSettings& settings) {
    dry.setSize(2, maximumBlockSize, false, true, false);
    equaliser.prepare(sampleRate);
    compressor.prepare({sampleRate, static_cast<juce::uint32>(maximumBlockSize), 2});
    for (auto* smoother : {&inputGain, &outputGain, &wetMix}) smoother->reset(sampleRate, 0.02);
    update(settings);
    for (auto* smoother : {&inputGain, &outputGain, &wetMix}) smoother->setCurrentAndTargetValue(smoother->getTargetValue());
}

void ChannelStrip::update(const StripSettings& s) {
    equaliser.setGains(s.lowDb, s.midDb, s.highDb);
    saturator.setDrive(s.drive);
    compressor.setThreshold(s.thresholdDb);
    compressor.setRatio(s.ratio);
    compressor.setAttack(s.attackMs);
    compressor.setRelease(s.releaseMs);
    inputGain.setTargetValue(juce::Decibels::decibelsToGain(s.inputDb));
    outputGain.setTargetValue(juce::Decibels::decibelsToGain(s.outputDb));
    wetMix.setTargetValue(s.wet);
}

void ChannelStrip::process(juce::dsp::AudioBlock<float> stereo) {
    const auto capacity = static_cast<size_t>(dry.getNumSamples());
    if (capacity == 0 || stereo.getNumChannels() != 2) return;
    for (size_t at = 0; at < stereo.getNumSamples(); at += capacity)
        processChunk(stereo.getSubBlock(at, juce::jmin(capacity, stereo.getNumSamples() - at)));
}

void ChannelStrip::processChunk(juce::dsp::AudioBlock<float> block) {
    const auto n = block.getNumSamples();
    float* left = block.getChannelPointer(0);
    float* right = block.getChannelPointer(1);
    dry.copyFrom(0, 0, left, static_cast<int>(n));
    dry.copyFrom(1, 0, right, static_cast<int>(n));

    for (size_t i = 0; i < n; ++i) {
        const float gain = inputGain.getNextValue();
        left[i]  = saturator.processSample(equaliser.processSample(0, left[i] * gain));
        right[i] = saturator.processSample(equaliser.processSample(1, right[i] * gain));
    }

    juce::dsp::ProcessContextReplacing<float> context(block);
    compressor.process(context);

    const float* dryLeft = dry.getReadPointer(0);
    const float* dryRight = dry.getReadPointer(1);
    for (size_t i = 0; i < n; ++i) {
        const float wet = wetMix.getNextValue(), gain = outputGain.getNextValue();
        left[i]  = (wet * left[i]  + (1.0f - wet) * dryLeft[i])  * gain;
        right[i] = (wet * right[i] + (1.0f - wet) * dryRight[i]) * gain;
    }
}
