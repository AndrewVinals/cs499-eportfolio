# Milestone Three changes

- Replaced the original non-band-specific low/mid/high proxies with complementary low/mid/high one-pole analysis bands.
- Added two per-channel fixed-size filter-state arrays to the processor class.
- Calculated smoothing coefficients once in `prepareToPlay`, using the host sample rate.
- Reset analysis states on preparation; avoid dynamic allocations in the analysis loop.
- Accumulate squared band values with a consistent normalization across all bands.
- Preserve the existing EQ, compression, saturation, wet/dry mix, parameter IDs, and UI.

## Trade-offs and limitations
Two first-order filters are cheaper than an FFT but offer broad transitions and imperfect isolation. These values support coarse visual analysis, not actual frequency masking detection. Existing DSP coefficient creation in `processBlock` was inherited from Milestone Two and is outside the scope of this algorithm change.

## Verification
Static checks included and executed; no JUCE build or DAW playback test performed in this environment.
