# AetherMix v0.1 — Neutron-inspired VST3 mixing suite

An **original**, independently implemented JUCE/C++ audio plugin. It is not affiliated with or a copy of iZotope.

## Status

**Source project, not a precompiled DLL/VST3.** Initial implementation includes stereo input/output, three fixed-frequency EQ bands (low shelf 150 Hz, mid bell 1.1 kHz, high shelf 5.5 kHz), compressor, tanh saturation, wet/dry mix, meters, DAW automation and state persistence. The 'Analyze + Apply' button provides simple RMS-driven heuristics, **not machine learning**. It requires playback before use. The energy proxies are placeholders and are not a calibrated spectrum analyzer.

## Windows build (Visual Studio 2022)

Prerequisites: Visual Studio 2022 with **Desktop development with C++**, CMake 3.22+, Git, internet access on first configure.

From PowerShell in this folder:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --target AetherMix_VST3
```

CMake fetches JUCE 8.0.10 from GitHub at configure time. Locate the resulting `AetherMix.vst3` bundle under `build/AetherMix_artefacts/Release/VST3/` (or search the build directory for `AetherMix.vst3`). Copy the whole bundle into `C:\Program Files\Common Files\VST3\` and rescan VST3 plugins in Ableton Live 12.

If CMake reports a compiler or SDK error, verify the Visual Studio C++ workload is installed. If Git download fails, check internet access.

## Safety / limitations

This is an early, untested source prototype; it has **not been compiled or tested in Ableton** in this environment. Use it on duplicate projects and turn down monitors during first tests. EQ filter coefficients are refreshed per block, which can click during rapid automation; the dry buffer currently allocates in `processBlock`, which is **not real-time safe** and should be replaced by a preallocated scratch buffer before serious use. The compressor uses a JUCE stereo processor; advanced sidechain, lookahead, oversampling, true-peak protection and loudness analysis are not implemented.

## Roadmap

1. v0.2: preallocated buffers, smoothed parameters, spectrum FFT, draggable EQ, gain reduction meter.
2. v0.3: multiband compressor, dynamic EQ, transient shaping, stereo imaging, oversampling.
3. v0.4: cross-track masking via inter-plugin communication, preset browser and undo.
4. v0.5: ONNX Runtime instrument classifier and mix recommendations with user confirmation; dataset, licensing, model size and CPU budgets to be evaluated.
5. v1.0: extensive DAW validation, regression tests, DSP quality benchmarks, installer and signed builds.

## License

Source is provided as a starting point. JUCE and any later ML model/dependencies have their own licensing terms; review commercial distribution obligations before shipping.
