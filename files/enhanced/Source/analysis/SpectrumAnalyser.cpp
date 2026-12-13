#include "SpectrumAnalyser.h"

SpectrumAnalyser::SpectrumAnalyser()
    : window(size), history(size, 0.0f), work(size * 2) {
    for (int i = 0; i < size; ++i)
        window[static_cast<size_t>(i)] = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * static_cast<float>(i) / size);
    bandDb.fill(floorDb);
}

void SpectrumAnalyser::push(float sample) {
    history[next] = sample;
    next = (next + 1) % history.size();
}

const BandLevels& SpectrumAnalyser::analyse(double sampleRate) {
    for (size_t i = 0; i < history.size(); ++i)
        work[i] = history[(next + i) % history.size()] * window[i];
    std::fill(work.begin() + size, work.end(), 0.0f);
    fft.performFrequencyOnlyForwardTransform(work.data(), true);

    // A Hann-windowed sine of amplitude A spreads A^2 * N^2/4 * 0.375 across its main lobe.
    const float scale = 4.0f / (static_cast<float>(size) * static_cast<float>(size) * 0.375f);
    const float binHz = static_cast<float>(sampleRate) / size;
    const float halfBand = std::exp2(1.0f / 6.0f);
    for (size_t b = 0; b < spectrumBands; ++b) {
        const float centre = bandCentreHz(b);
        const int first = juce::jlimit(1, size / 2, juce::roundToInt(centre / halfBand / binHz));
        const int last = juce::jlimit(first + 1, size / 2 + 1, juce::roundToInt(centre * halfBand / binHz));
        float sum = 0.0f;
        for (int bin = first; bin < last; ++bin) sum += work[static_cast<size_t>(bin)] * work[static_cast<size_t>(bin)];
        power[b] += 0.35f * (sum * scale - power[b]); // steady enough to read, quick enough to follow
        bandDb[b] = juce::jmax(floorDb, 10.0f * std::log10(power[b] + 1.0e-12f));
    }
    return bandDb;
}
