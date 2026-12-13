# CS 499 Milestone Three — Algorithms and Data Structures

## Contents
- `Original/`: original four source files from the submitted Milestone Two package.
- `Enhanced/`: four source files based on the Milestone Two enhanced version, with Milestone Three changes in PluginProcessor.h/.cpp.
- `CHANGELOG.md`: explanation and verification notes.
- `check_source.py`: static source checks (not a compilation or audio validation).

## Algorithm
The previous `lowEnergy`, `midEnergy`, and `highEnergy` values were based on unrelated signal statistics (sample squared, absolute sample, and first difference). They were not frequency-separated bands. The new implementation uses two one-pole low-pass states per channel, with cutoffs near 200 Hz and 2,500 Hz, to derive low, mid, and high residual components. It accumulates squared amplitudes for each component, producing comparable band-energy estimates. Complexity is O(samples × channels) time and O(channels) additional state. All analysis state is fixed-size and initialized in `prepareToPlay`.

These are approximate bands, **not** FFT spectra, masking detection, or automatic cross-track correction. They do not establish perceptual loudness or calibrated spectral power.

## Build and validation
JUCE project/build configuration is not included in the source archive. The included static check can be run with `python check_source.py`. Compile and audio-test the plugin in the original JUCE project before final ePortfolio publication. In particular, verify silence, mono/stereo host constraints, changing sample rates, audio continuity, and band-response behavior with low/mid/high test tones.
