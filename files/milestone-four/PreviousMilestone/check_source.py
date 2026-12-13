from pathlib import Path
p = Path(__file__).resolve().parent
h = (p/'Enhanced'/'PluginProcessor.h').read_text()
s = (p/'Enhanced'/'PluginProcessor.cpp').read_text()
assert 'analysisLowState' in h and 'analysisHighLowpassState' in h
assert 'std::exp(' in s and 'midBand = upperState - lowState' in s
assert 'hiSum += highBand * highBand' in s
assert 'previousInputSamples' not in s
assert all((p/'Original'/f).exists() and (p/'Enhanced'/f).exists() for f in ('PluginProcessor.h','PluginProcessor.cpp','PluginEditor.h','PluginEditor.cpp'))
print('Static source checks passed (not a compilation or runtime test).')
