#include "MaskingDetector.h"
#include <algorithm>
#include <cmath>

float bandCentreHz(std::size_t band) { return 40.0f * std::exp2(static_cast<float>(band) / 3.0f); }

MaskingReport detectMasking(const BandLevels& track, const BandLevels& reference) {
    constexpr float silenceDb = -70.0f;     // ignore bands near the noise floor
    constexpr float prominenceRange = 30.0f; // a band this far below its track's peak is not prominent
    constexpr float overlapRange = 12.0f;    // a louder band hides the other rather than competing
    constexpr float minimumSeverity = 0.25f;

    const float trackPeak = *std::max_element(track.begin(), track.end());
    const float referencePeak = *std::max_element(reference.begin(), reference.end());

    std::array<MaskingConflict, spectrumBands> candidates;
    std::size_t found = 0;
    for (std::size_t b = 0; b < spectrumBands; ++b) {
        const float a = track[b], r = reference[b];
        if (!(a > silenceDb && r > silenceDb)) continue;
        const float overlap = 1.0f - std::abs(a - r) / overlapRange;
        const float prominence = 1.0f - std::max(trackPeak - a, referencePeak - r) / prominenceRange;
        if (overlap <= 0.0f || prominence <= 0.0f) continue;
        const float severity = overlap * prominence;
        if (severity >= minimumSeverity) candidates[found++] = {bandCentreHz(b), severity, r > a};
    }

    MaskingReport report;
    report.count = std::min(found, MaskingReport::maximum);
    std::partial_sort_copy(candidates.begin(), candidates.begin() + static_cast<std::ptrdiff_t>(found),
                           report.conflicts.begin(), report.conflicts.begin() + static_cast<std::ptrdiff_t>(report.count),
                           [](const auto& x, const auto& y) { return x.severity > y.severity; });
    return report;
}
