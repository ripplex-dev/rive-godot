"""Verify and summarize a complete device benchmark from the repository root."""
import csv
import hashlib
from pathlib import Path
import statistics
import sys

platform, directory, pid = sys.argv[1:]
base = Path(directory)
driver = {'android': 'vulkan', 'ios': 'metal'}[platform]
lines = (base / 'run.txt').read_text().splitlines()
sources = [Path('src/atlas.cpp'), Path('example/benchmark.gd')]
digests = [hashlib.sha256(p.read_bytes()).hexdigest() for p in sources]
if not lines or lines[0].split() != [pid, driver, *digests]:
    raise SystemExit('Wrong process, renderer or sources')
if lines[-1] != 'PASS' or any(s.startswith(('FAIL', 'INTERRUPTED')) for s in lines):
    raise SystemExit('Incomplete or interrupted run')

print('step tile FPS p95_ms max_ms over_25ms setup_ms first_ms footprint_KiB')
ends = [line.split() for line in lines if line.startswith('end ')]
if len(ends) != 5:
    raise SystemExit('Expected five steps')
for i, size in enumerate((512, 192, 192, 512, 192)):
    with (base / f'{i}.csv').open() as stream:
        rows = list(csv.DictReader(stream))
    if ends[i][1:3] != [str(i), '16'] or [int(r['frame']) for r in rows] != list(range(360)):
        raise SystemExit(f'Wrong step or frame sequence: {i}')
    masks = [int(r['mask']) for r in rows]
    if i == 0:
        baseline = masks
    if i < 4 and masks != baseline:
        raise SystemExit(f'Animation states differ at step {i}')
    if i == 4 and masks[5::30] != [0x5555, 0xAAAA] * 6:
        raise SystemExit('Forced replay missed a toggle')
    dt = sorted(int(r['interval_us']) for r in rows[60:])
    print(i, size, f'{1e6 / statistics.mean(dt):.2f}', dt[284] / 1000, dt[-1] / 1000,
          sum(t > 25000 for t in dt), int(ends[i][3]) / 1000,
          int(rows[0]['interval_us']) / 1000, ends[i][4])

visits = [list(map(int, line.split()[1:])) for line in lines if line.startswith('visit ')]
loads = [list(map(int, line.split()[1:])) for line in lines if line.startswith('preload ')]
modes = [0, 1, 2, 2, 1, 0]
if [v[:2] for v in visits] != [[m, i] for m in modes for i in range(4)] or [v[0] for v in loads] != modes:
    raise SystemExit('Incomplete handoff sequence')
print('mode preload_ms open_ms through_post_draw_ms close_ms (median, visits 2-4)')
for mode, name in enumerate(('release', 'file', 'pool')):
    warm = [v for v in visits if v[0] == mode and v[1] > 0]
    print(name, statistics.median(t for m, t in loads if m == mode) / 1000,
          *(statistics.median(row[i] for row in warm) / 1000 for i in (2, 3, 4)))
