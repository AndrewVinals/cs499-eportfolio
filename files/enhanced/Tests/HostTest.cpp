// Loads the built AetherMix.vst3 through JUCE's VST3 host, as a DAW would, and exercises it.
// This is a smoke test of the binary, not a replacement for a session in a real DAW.
#include <JuceHeader.h>
#include <cstdio>

static int failures = 0;
#define CHECK(condition) do { if (!(condition)) { ++failures; std::printf("FAIL line %d  %s\n", __LINE__, #condition); } } while (false)

int main(int argc, char** argv) {
    if (argc != 2) { std::puts("usage: HostTest <AetherMix.vst3>"); return 2; }
    juce::ScopedJuceInitialiser_GUI gui;
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> found;
    format.findAllTypesForFile(found, argv[1]);
    CHECK(found.size() == 1);
    if (found.isEmpty()) return 1;

    juce::String error;
    const auto create = [&] { return format.createInstanceFromDescription(*found[0], 48000.0, 512, error); };
    auto plugin = create();
    if (plugin == nullptr) { std::printf("FAIL could not create plugin: %s\n", error.toRawUTF8()); return 1; }
    CHECK(plugin->getName() == "AetherMix");
    CHECK(plugin->getBusCount(true) == 2); // main input and reference side-chain

    juce::MidiBuffer midi;
    for (const bool sideChain : {false, true})
        for (const double rate : {44100.0, 48000.0, 96000.0})
            for (const int block : {1, 64, 512, 2048}) {
                plugin->releaseResources();
                CHECK(plugin->getBus(true, 1)->enable(sideChain));
                plugin->setRateAndBufferSizeDetails(rate, block);
                plugin->prepareToPlay(rate, block);
                juce::AudioBuffer<float> b(juce::jmax(plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels()), block);
                juce::Random rng(499);
                bool finite = true;
                for (int pass = 0; pass < 50; ++pass) {
                    for (int c = 0; c < b.getNumChannels(); ++c) for (int i = 0; i < block; ++i) b.setSample(c, i, rng.nextFloat() - 0.5f);
                    for (auto* p : plugin->getParameters()) if (p->isAutomatable()) p->setValue(rng.nextFloat()); // hostile automation
                    plugin->processBlock(b, midi);
                    for (int c = 0; c < 2; ++c) for (int i = 0; i < block; ++i) finite = finite && std::isfinite(b.getSample(c, i));
                }
                CHECK(finite);
            }

    for (auto* p : plugin->getParameters()) if (p->getName(64) == "Low Shelf dB") p->setValueNotifyingHost(0.75f);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
    juce::MemoryBlock state; plugin->getStateInformation(state);
    auto second = create();
    second->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
    bool restored = false;
    for (auto* p : second->getParameters()) if (p->getName(64) == "Low Shelf dB") restored = std::abs(p->getValue() - 0.75f) < 0.01f;
    CHECK(restored);

    for (int i = 0; i < 3; ++i) { // open and close the editor
        std::unique_ptr<juce::AudioProcessorEditor> editor(plugin->createEditorIfNeeded());
        CHECK(editor != nullptr && editor->getWidth() >= 880);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    }
    plugin->releaseResources();
    std::printf("VST3 host test: %s\n", failures == 0 ? "passed" : "FAILED");
    return failures == 0 ? 0 : 1;
}
