#pragma once
#include <array>
#include <cstddef>

// Third-octave bands shared by the spectrum analyser and the masking detector.
inline constexpr std::size_t spectrumBands = 28; // 40 Hz to about 20 kHz
using BandLevels = std::array<float, spectrumBands>; // dBFS
float bandCentreHz(std::size_t band);

struct MaskingConflict {
    float centreHz = 0.0f;
    float severity = 0.0f;       // 0 = no overlap, 1 = equally strong in both tracks' peak band
    bool referenceIsLouder = false;
};

struct MaskingReport {
    static constexpr std::size_t maximum = 3;
    std::array<MaskingConflict, maximum> conflicts {};
    std::size_t count = 0;       // conflicts are sorted, most severe first
};

// Compares this track with a reference track. Severity is a level-overlap heuristic,
// not a psychoacoustic masking threshold. O(B log K) time, O(B) stack space.
MaskingReport detectMasking(const BandLevels& track, const BandLevels& reference);
