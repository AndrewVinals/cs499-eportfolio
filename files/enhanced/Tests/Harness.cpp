// Drives one AetherMix build offline. The same file is compiled against several source versions.
#include "PluginProcessor.h"
#include <chrono>
#include <cstdio>
#include <random>
#if defined(_MSC_VER) && defined(_DEBUG)
 #include <crtdbg.h>
 // The CRT hook sees every thread, so calls are attributed to the thread that runs processBlock.
 static std::atomic<long> allocations{0}, otherThreads{0}; static std::atomic<bool> counting{false}; static thread_local bool audioThread = false;
 static int __cdecl hook(int type, void*, size_t, int, long, const unsigned char*, int) { if (counting && type != _HOOK_FREE) ++(audioThread ? allocations : otherThreads); return 1; }
#endif
static void set(AetherMixAudioProcessor& p, const char* id, float v) { auto* q = p.parameters.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); }
static void fill(juce::AudioBuffer<float>& b) {
    std::mt19937 rng(499); // raw engine output: identical on every platform
    for (int i = 0; i < b.getNumSamples(); ++i) for (int c = 0; c < 2; ++c)
        b.setSample(c, i, 0.25f * std::sin(0.02f * (float) i * (float)(c + 1)) + 0.2f * ((float) rng() / 4294967296.0f - 0.5f));
}
static void settings(AetherMixAudioProcessor& p) {
    set(p,"input",3); set(p,"output",-2); set(p,"low",4); set(p,"mid",-3); set(p,"high",2); set(p,"threshold",-24);
    set(p,"ratio",4); set(p,"attack",10); set(p,"release",100); set(p,"drive",0.3f); set(p,"mix",70);
}
int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::String mode = argc > 1 ? argv[1] : "";
    AetherMixAudioProcessor p; juce::MidiBuffer midi; settings(p);
    if (mode == "render" && argc == 5) {             // render <file> <sampleRate> <block>
        const int block = std::atoi(argv[4]); juce::AudioBuffer<float> all(2, 96000); fill(all);
        p.prepareToPlay(std::atof(argv[3]), block);
        for (int at = 0; at < all.getNumSamples(); at += block) {
            float* ch[] { all.getWritePointer(0, at), all.getWritePointer(1, at) };
            juce::AudioBuffer<float> view(ch, 2, juce::jmin(block, all.getNumSamples() - at)); p.processBlock(view, midi);
        }
        FILE* f = std::fopen(argv[2], "wb"); if (!f) return 1;
        for (int c = 0; c < 2; ++c) std::fwrite(all.getReadPointer(c), 4, (size_t) all.getNumSamples(), f);
        std::fclose(f); return 0;
    }
    if (mode == "bench") {                             // median ns/sample over 15 runs per block size
        for (int block : {64, 256, 1024}) {
            p.prepareToPlay(48000, block); juce::AudioBuffer<float> src(2, block), b(2, block); fill(src); std::vector<double> t;
            for (int run = 0; run < 15; ++run) { const int loops = 2000000 / block; const auto a = std::chrono::steady_clock::now();
                for (int i = 0; i < loops; ++i) { b.copyFrom(0,0,src,0,0,block); b.copyFrom(1,0,src,1,0,block); p.processBlock(b, midi); }
                t.push_back(std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-a).count() / ((double) loops * block)); }
            std::sort(t.begin(), t.end()); std::printf("block %4d: median %.2f ns/sample-frame (min %.2f, max %.2f)\n", block, t[7], t.front(), t.back());
        }
        return 0;
    }
    if (mode == "allocs") {
       #if defined(_MSC_VER) && defined(_DEBUG)
        p.prepareToPlay(48000, 512); juce::AudioBuffer<float> b(2, 512); fill(b); for (int i=0;i<4;++i) p.processBlock(b, midi);
        _CrtSetAllocHook(hook); audioThread = counting = true; for (int i = 0; i < 1000; ++i) p.processBlock(b, midi); counting = false; _CrtSetAllocHook(nullptr);
        std::printf("heap allocations in processBlock: %ld in 1000 calls (other threads: %ld)\n", allocations.load(), otherThreads.load());
        return argc > 2 && allocations.load() > std::atol(argv[2]) ? 1 : 0;
       #else
        std::puts("SKIP: allocation counting needs an MSVC Debug build"); return 77;
       #endif
    }
    if (mode == "snapshot" && argc == 3) {
        p.prepareToPlay(48000, 512); juce::AudioBuffer<float> b(2, 512); fill(b); p.processBlock(b, midi);
        std::unique_ptr<juce::AudioProcessorEditor> e(p.createEditor());
        juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
        auto img = e->createComponentSnapshot(e->getLocalBounds()); juce::FileOutputStream out{juce::File(juce::String(argv[2]))};
        return out.openedOk() && out.setPosition(0) && out.truncate().wasOk() && juce::PNGImageFormat().writeImageToStream(img, out) ? 0 : 1;
    }
    if (mode == "compare" && argc == 4) {              // largest sample difference between two renders
        juce::MemoryBlock a, b;
        const auto cwd = juce::File::getCurrentWorkingDirectory();
        if (!cwd.getChildFile(argv[2]).loadFileAsData(a) || !cwd.getChildFile(argv[3]).loadFileAsData(b) || a.isEmpty() || a.getSize() != b.getSize()) return 1;
        const auto *x = static_cast<const float*>(a.getData()), *y = static_cast<const float*>(b.getData()); float worst = 0.0f;
        for (size_t i = 0; i < a.getSize() / sizeof(float); ++i) worst = juce::jmax(worst, std::abs(x[i] - y[i]));
        std::printf("largest difference %.3g over %d samples\n", worst, (int) (a.getSize() / sizeof(float)));
        return worst <= 1.0e-6f ? 0 : 1; // -120 dBFS
    }
    std::puts("usage: render <file> <sampleRate> <block> | bench | allocs [max] | compare <a> <b> | snapshot <png>"); return 2;
}
