# AetherMix

A stereo VST3 mixing plugin in C++20 and JUCE 8: three-band EQ, saturation, compression, wet/dry mix,
output spectrum, side-chain overlap detection, and a local SQLite preset and analysis store.
This is the featured artifact of a CS 499 capstone ePortfolio. It is an independent project and is not
affiliated with any commercial plugin vendor.

The "Analyze + Apply" assistant is a small set of fixed rules driven by input level. It is not machine learning.

## Build and test (Windows)

Needs Visual Studio with *Desktop development with C++*, CMake 3.22 or later, Git, and internet access for the
first configure, which downloads JUCE 8.0.10 and SQLite 3.55.0 (checked against its published SHA3-256).

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

To use the plugin, copy the whole `build/AetherMix_artefacts/Release/VST3/AetherMix.vst3` folder to
`C:\Program Files\Common Files\VST3\` and rescan in your DAW. To use overlap detection, route another
track to AetherMix's side-chain input.

## Layout

| Path | Responsibility | Thread |
|---|---|---|
| `Source/PluginProcessor.*` | JUCE entry point, bus layout, session state | audio + message |
| `Source/PluginEditor.*` | Interface | message |
| `Source/Parameters.h` | The one definition of every parameter and its range | any |
| `Source/dsp/ChannelStrip.*` | EQ, saturation, compression, gain | audio |
| `Source/analysis/BandEnergyMeter.h` | Three-band energy from one-pole filters | audio |
| `Source/analysis/SampleFifo.h` | Wait-free ring buffer between the threads | both |
| `Source/analysis/SpectrumAnalyser.*` | 4096-point FFT reduced to third-octave bands | message |
| `Source/analysis/MaskingDetector.*` | Ranks bands where two tracks overlap | message |
| `Source/data/PresetStore.*` | SQLite schema, validation, migration | message only |
| `Tests/` | Unit, regression, allocation, host and benchmark programs | |

## What the tests establish

- `unit`: analysis accuracy at 44.1, 48 and 96 kHz; ring-buffer ordering across threads; oversized blocks;
  hostile session data; database validation, rollback, locking, corruption and migration; editor layout.
- `audio_unchanged_*`: the enhanced plugin renders the same audio as the untouched v0.2 baseline
  (`Tests/baseline_v0_2`) with every stage active and settings held constant.
- `no_audio_thread_allocations`: no heap allocation in 1,000 callbacks. Needs the Debug configuration.
- `vst3_host`: the built VST3 loads, processes, restores state and opens its editor in a JUCE host.

`HarnessOriginal bench` and `HarnessEnhanced bench` time the two versions.

## Known limitations

- Not yet tested in a commercial DAW, and not code-signed.
- EQ, compressor and drive changes apply per host block, so fast automation may be audible. Input, output and mix are smoothed.
- Overlap detection compares band levels. It is not a psychoacoustic masking model, and it suggests nothing automatically.
- Below about 60 Hz a third-octave band is close to one FFT bin, so low bands are approximate.

## Licensing

SQLite is public domain. JUCE is licensed separately (AGPLv3 or a JUCE licence); review its terms before
distributing builds.
