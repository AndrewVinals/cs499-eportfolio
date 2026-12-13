#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>


juce::AudioProcessorValueTreeState::ParameterLayout AetherMixAudioProcessor::makeLayout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    auto add = [&p](const char* id, const char* name, float lo, float hi, float initial, float step = 0.1f) {
        p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id, 1}, name, juce::NormalisableRange<float>{lo, hi, step}, initial));
    };
    add("input", "Input Gain dB", -24, 24, 0); add("output", "Output Gain dB", -24, 24, 0);
    add("low", "Low Shelf dB", -18, 18, 0); add("mid", "Mid Bell dB", -18, 18, 0); add("high", "High Shelf dB", -18, 18, 0);
    add("threshold", "Compressor Threshold dB", -48, 0, -18); add("ratio", "Compressor Ratio", 1, 12, 3);
    add("attack", "Attack ms", 1, 100, 15); add("release", "Release ms", 10, 500, 120);
    add("drive", "Saturation Drive", 0, 1, 0, 0.01f); add("mix", "Wet Mix Percent", 0, 100, 100, 1);
    return {p.begin(), p.end()};
}
AetherMixAudioProcessor::AetherMixAudioProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true).withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "PARAMETERS", makeLayout()) {}

bool AetherMixAudioProcessor::isBusesLayoutSupported(const BusesLayout& b) const {
    return b.getMainInputChannelSet() == juce::AudioChannelSet::stereo() && b.getMainOutputChannelSet() == b.getMainInputChannelSet();
}
void AetherMixAudioProcessor::prepareToPlay(double sr, int block) {
    currentSampleRate = sr > 0.0 ? sr : 44100.0;
    dryBuffer.setSize(2, juce::jmax(1, block), false, false, true);
    dryBuffer.clear();
    analysisLowState.fill(0.0f);
    analysisHighLowpassState.fill(0.0f);
    // Stable one-pole smoothing coefficients derived from sample rate.
    lowSmoothing = std::exp(-2.0f * juce::MathConstants<float>::pi * 200.0f / static_cast<float>(currentSampleRate));
    highSmoothing = std::exp(-2.0f * juce::MathConstants<float>::pi * 2500.0f / static_cast<float>(currentSampleRate));
    juce::dsp::ProcessSpec spec{currentSampleRate, static_cast<juce::uint32>(juce::jmax(1, block)), 2};
    compressor.prepare(spec); compressor.reset();
    juce::dsp::ProcessSpec mono{currentSampleRate, static_cast<juce::uint32>(juce::jmax(1, block)), 1};
    for (auto* bank : {&lowFilters, &midFilters, &highFilters})
        for (auto& filter : *bank) { filter.prepare(mono); filter.reset(); }
}
void AetherMixAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int channels = juce::jmin(2, buffer.getNumChannels());
    if (n == 0 || channels == 0) return;
    // A host can supply a larger block than its declared maximum. Bypass safely
    // rather than allocating memory on the real-time audio callback.
    if (n > dryBuffer.getNumSamples()) {
        inputRmsDb.store(-100.0f);
        outputRmsDb.store(-100.0f);
        return;
    }
    const auto value = [this](const char* id) { return parameters.getRawParameterValue(id)->load(); };
    for (int c = 0; c < channels; ++c)
        dryBuffer.copyFrom(c, 0, buffer, c, 0, n);
    float inSum = 0.0f, outSum = 0.0f, loSum = 0.0f, miSum = 0.0f, hiSum = 0.0f;
    const auto lowCoeff = juce::dsp::IIR::Coefficients<float>::makeLowShelf(currentSampleRate, 150.0f, 0.7071f, juce::Decibels::decibelsToGain(value("low")));
    const auto midCoeff = juce::dsp::IIR::Coefficients<float>::makePeakFilter(currentSampleRate, 1100.0f, 0.85f, juce::Decibels::decibelsToGain(value("mid")));
    const auto highCoeff = juce::dsp::IIR::Coefficients<float>::makeHighShelf(currentSampleRate, 5500.0f, 0.7071f, juce::Decibels::decibelsToGain(value("high")));
    compressor.setThreshold(value("threshold")); compressor.setRatio(value("ratio"));
    compressor.setAttack(value("attack")); compressor.setRelease(value("release"));
    const float inputGain = juce::Decibels::decibelsToGain(value("input"));
    const float outputGain = juce::Decibels::decibelsToGain(value("output"));
    const float drive = value("drive"), wet = value("mix") / 100.0f;
    for (int c = 0; c < channels; ++c) {
        *lowFilters[c].coefficients = *lowCoeff;
        *midFilters[c].coefficients = *midCoeff;
        *highFilters[c].coefficients = *highCoeff;
        auto* data = buffer.getWritePointer(c);
        for (int i = 0; i < n; ++i) {
            const float x = data[i];
            inSum += x * x;
            // Three complementary approximate frequency bands from the unprocessed input.
            // Two fixed-state low-pass recurrences cost O(1) per sample and channel.
            auto& lowState = analysisLowState[static_cast<size_t>(c)];
            auto& upperState = analysisHighLowpassState[static_cast<size_t>(c)];
            lowState = lowSmoothing * lowState + (1.0f - lowSmoothing) * x;
            upperState = highSmoothing * upperState + (1.0f - highSmoothing) * x;
            const float lowBand = lowState;
            const float midBand = upperState - lowState;
            const float highBand = x - upperState;
            loSum += lowBand * lowBand;
            miSum += midBand * midBand;
            hiSum += highBand * highBand;
            float y = highFilters[c].processSample(midFilters[c].processSample(lowFilters[c].processSample(x * inputGain)));
            if (drive > 0.0001f) { const float k = 1.0f + 12.0f * drive; y = std::tanh(k * y) / std::tanh(k); }
            data[i] = y;
        }
    }
    juce::dsp::AudioBlock<float> block(buffer);
    juce::dsp::ProcessContextReplacing<float> context(block);
    compressor.process(context);
    for (int c = 0; c < channels; ++c) {
        auto* data = buffer.getWritePointer(c);
        const auto* dry = dryBuffer.getReadPointer(c);
        for (int i = 0; i < n; ++i) {
            data[i] = (wet * data[i] + (1.0f - wet) * dry[i]) * outputGain;
            outSum += data[i] * data[i];
        }
    }
    const float count = static_cast<float>(n * juce::jmax(1, channels));
    inputRmsDb.store(juce::Decibels::gainToDecibels(std::sqrt(inSum/count), -100.0f));
    outputRmsDb.store(juce::Decibels::gainToDecibels(std::sqrt(outSum/count), -100.0f));
    lowEnergy.store(loSum/count); midEnergy.store(miSum/count); highEnergy.store(hiSum/count);
}
void AetherMixAudioProcessor::applyAssistantSuggestion() {
    // Call only from the message thread. Deterministic, conservative starting points.
    const float rms = inputRmsDb.load();
    if (rms <= -85.0f) return;
    auto set = [this](const char* id, float v) {
        if (auto* p = parameters.getParameter(id)) {
            p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(v)); p->endChangeGesture();
        }
    };
    set("threshold", juce::jlimit(-32.0f, -8.0f, rms - 6.0f));
    set("ratio", 2.5f); set("attack", 20.0f); set("release", 140.0f);
    set("low", 0.0f); set("mid", -1.5f); set("high", 0.5f);
}
void AetherMixAudioProcessor::getStateInformation(juce::MemoryBlock& b) {
    if (auto xml = parameters.copyState().createXml()) copyXmlToBinary(*xml, b);
}
void AetherMixAudioProcessor::setStateInformation(const void* d, int size) {
    if (d == nullptr || size <= 0) return;
    if (auto xml = getXmlFromBinary(d, size))
        if (xml->hasTagName(parameters.state.getType())) parameters.replaceState(juce::ValueTree::fromXml(*xml));
}
juce::AudioProcessorEditor* AetherMixAudioProcessor::createEditor() { return new AetherMixAudioProcessorEditor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new AetherMixAudioProcessor(); }
