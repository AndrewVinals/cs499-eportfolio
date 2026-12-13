#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

namespace {
float toDb(float meanSquare) { return juce::Decibels::gainToDecibels(std::sqrt(meanSquare), -100.0f); }
}

juce::AudioProcessorValueTreeState::ParameterLayout AetherMixAudioProcessor::makeLayout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    for (const auto& s : parameterSpecs)
        p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{s.id, 1}, s.name,
            juce::NormalisableRange<float>{s.minimum, s.maximum, s.step}, s.initial));
    return {p.begin(), p.end()};
}

AetherMixAudioProcessor::AetherMixAudioProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                      .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                                      .withInput("Reference", juce::AudioChannelSet::stereo(), false)),
      parameters(*this, nullptr, "PARAMETERS", makeLayout()) {
    for (size_t i = 0; i < parameterSpecs.size(); ++i)
        rawValues[i] = parameters.getRawParameterValue(parameterSpecs[i].id);
}

bool AetherMixAudioProcessor::isBusesLayoutSupported(const BusesLayout& b) const {
    const auto stereo = juce::AudioChannelSet::stereo();
    if (b.getMainInputChannelSet() != stereo || b.getMainOutputChannelSet() != stereo) return false;
    const auto reference = b.getChannelSet(true, 1);
    return reference.isDisabled() || reference == stereo || reference == juce::AudioChannelSet::mono();
}

StripSettings AetherMixAudioProcessor::readSettings() const {
    const auto v = [this](size_t i) { return rawValues[i]->load(std::memory_order_relaxed); };
    // Same order as parameterSpecs.
    return {v(0), v(1), v(2), v(3), v(4), v(5), v(6), v(7), v(8), v(9), v(10) / 100.0f};
}

void AetherMixAudioProcessor::prepareToPlay(double sampleRate, int block) {
    const double rate = std::isfinite(sampleRate) && sampleRate > 0.0 ? sampleRate : 44100.0;
    strip.prepare(rate, juce::jmax(1, block), readSettings());
    bands.prepare(rate);
}

void AetherMixAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    if (n == 0 || buffer.getNumChannels() < 2) return;

    // The side-chain is only listened to. It shares the buffer but never reaches the output.
    const int referenceChannels = juce::jmin(getChannelCountOfBus(true, 1), buffer.getNumChannels() - 2);
    referenceConnected.store(referenceChannels > 0, std::memory_order_relaxed);
    for (int i = 0; i < n && referenceChannels > 0; ++i) {
        float sum = 0.0f;
        for (int c = 0; c < referenceChannels; ++c) sum += buffer.getReadPointer(2 + c)[i];
        if (!referenceSamples.push(sum / static_cast<float>(referenceChannels))) break;
    }

    float inSum = 0.0f, outSum = 0.0f;
    bands.beginBlock();
    for (size_t c = 0; c < 2; ++c) {
        const float* x = buffer.getReadPointer(static_cast<int>(c));
        for (int i = 0; i < n; ++i) { inSum += x[i] * x[i]; bands.push(c, x[i]); }
    }

    strip.update(readSettings());
    strip.process(juce::dsp::AudioBlock<float>(buffer).getSubsetChannelBlock(0, 2));

    const float* left = buffer.getReadPointer(0);
    const float* right = buffer.getReadPointer(1);
    bool displayHasRoom = true;
    for (int i = 0; i < n; ++i) {
        outSum += left[i] * left[i] + right[i] * right[i];
        displayHasRoom = displayHasRoom && trackSamples.push(0.5f * (left[i] + right[i]));
    }

    const float count = static_cast<float>(n) * 2.0f;
    inputRmsDb.store(toDb(inSum / count));
    outputRmsDb.store(toDb(outSum / count));
    lowEnergy.store(bands.energy()[0] / count);
    midEnergy.store(bands.energy()[1] / count);
    highEnergy.store(bands.energy()[2] / count);
}

ParameterValues AetherMixAudioProcessor::currentValues() const {
    ParameterValues values;
    for (size_t i = 0; i < parameterSpecs.size(); ++i) values[parameterSpecs[i].id] = rawValues[i]->load();
    return values;
}

void AetherMixAudioProcessor::applyValues(const ParameterValues& values) {
    for (const auto& [id, value] : values)
        if (auto* p = parameters.getParameter(id)) {
            p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(value)); p->endChangeGesture();
        }
}

void AetherMixAudioProcessor::applyAssistantSuggestion() {
    // Deterministic, conservative starting points. Not machine learning.
    const float rms = inputRmsDb.load();
    if (rms <= -85.0f) return;
    applyValues({{"threshold", juce::jlimit(-32.0f, -8.0f, rms - 6.0f)}, {"ratio", 2.5f}, {"attack", 20.0f},
                 {"release", 140.0f}, {"low", 0.0f}, {"mid", -1.5f}, {"high", 0.5f}});
}

void AetherMixAudioProcessor::getStateInformation(juce::MemoryBlock& b) {
    if (auto xml = parameters.copyState().createXml()) copyXmlToBinary(*xml, b);
}

void AetherMixAudioProcessor::setStateInformation(const void* d, int size) {
    if (d == nullptr || size <= 0) return;
    auto xml = getXmlFromBinary(d, size);
    if (xml == nullptr || !xml->hasTagName(parameters.state.getType())) return;
    auto state = juce::ValueTree::fromXml(*xml);
    // Session files are untrusted: drop unknown parameters, replace NaN and clamp to range.
    for (int i = state.getNumChildren(); --i >= 0;) {
        auto child = state.getChild(i);
        const auto* spec = findParameter(child.getProperty("id").toString().toStdString());
        if (spec == nullptr) { state.removeChild(i, nullptr); continue; }
        const float value = static_cast<float>(child.getProperty("value"));
        child.setProperty("value", std::isfinite(value) ? juce::jlimit(spec->minimum, spec->maximum, value) : spec->initial, nullptr);
    }
    parameters.replaceState(state);
}

juce::AudioProcessorEditor* AetherMixAudioProcessor::createEditor() { return new AetherMixAudioProcessorEditor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new AetherMixAudioProcessor(); }
