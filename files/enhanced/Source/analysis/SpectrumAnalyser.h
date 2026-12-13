#pragma once
#include <JuceHeader.h>
#include "MaskingDetector.h"
#include <vector>

// Message-thread FFT analyser. Keeps the latest 4096 samples and reduces them to
// third-octave levels, calibrated so that a full-scale sine reads 0 dBFS.
class SpectrumAnalyser {
public:
    static constexpr int order = 12, size = 1 << order;
    static constexpr float floorDb = -100.0f;

    SpectrumAnalyser();
    void push(float sample);
    const BandLevels& analyse(double sampleRate); // O(N log N)
    const BandLevels& levels() const { return bandDb; }

private:
    juce::dsp::FFT fft {order};
    std::vector<float> window, history, work;
    size_t next = 0;
    BandLevels power {}, bandDb {};
};
