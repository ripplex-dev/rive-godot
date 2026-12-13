import hashlib
import re
import sys
from pathlib import Path

platform, directory, pid = sys.argv[1:]
base = Path(directory)
sha = hashlib.sha256(Path('src/atlas.cpp').read_bytes()).hexdigest()
stage = hashlib.sha256(Path('example/stage.gd').read_bytes()).hexdigest()
os_name, driver = {'ios': ('iOS', 'metal'), 'android': ('Android', 'vulkan')}[platform]
header, *lines = (base / 'atlas.txt').read_text().splitlines()
build = 'custom_build' if platform == 'android' else 'official'
if header != f'{os_name} 4.8-stable ({build}) {driver} {sha} {stage} {pid}':
    raise SystemExit(f'wrong process, driver or source: {header}')

def expect(line):
    if not lines or lines.pop(0) != line:
        raise SystemExit(f'missing or unexpected record, expected: {line}')

expect('PASS shared')
expect('PASS media')
samples = []
for run in range(1, 51):
    for state in ('15 000', '39 100', '63 001', '91 000'):
        expect(f'{run}:{state}')
    expect(f'{run} closed sessions=0 contexts=0')
    if run in (5, 50):
        if platform == 'android':
            expect(f'mem {run} -1')
            text = (base / f'{run}.mem').read_text()
            if f'MEMINFO in pid {pid} [dev.riveatlas.sample]' not in text:
                raise SystemExit('wrong meminfo PID')
            samples.append({k: int(re.search(k + r':\s+(\d+)', text)[1]) for k in ('Native Heap', 'Graphics')})
        else:
            kib = int(lines[0].split()[-1])
            expect(f'mem {run} {kib}')
            if kib <= 0:
                raise SystemExit('missing footprint')
            samples.append({'footprint': kib})
expect('PASS interactive')
if any(not line.startswith('tap ') for line in lines):
    raise SystemExit('unexpected records after reopen')
for name, before in samples[0].items():
    after = samples[1][name]
    print(f'{name}: {before} -> {after} KiB ({after-before:+d})')
    if after - before > (32 if platform == 'ios' else 16) * 1024:
        raise SystemExit(f'{name} exceeded growth budget')
