from pathlib import Path
root=Path(__file__).parent
old=(root/'Original/PluginProcessor.cpp').read_text()
new=(root/'Enhanced/PluginProcessor.cpp').read_text()
assert 'original.makeCopyOf(buffer)' in old
assert 'original.makeCopyOf(buffer)' not in new
assert 'dryBuffer.copyFrom' in new
assert 'previousInputSamples' in new
assert 'i ? x - data[i-1]' not in new
assert 'if (d == nullptr || size <= 0)' in new
assert 'n > dryBuffer.getNumSamples()' in new
assert len(list((root/'Original').glob('*'))) == 4
assert len(list((root/'Enhanced').glob('*'))) == 4
print('PASS: 8 source-structure assertions; not a compile or audio runtime test')
