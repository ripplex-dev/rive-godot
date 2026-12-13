"""Check the operator's two-finger rating trial. A trace alone cannot prove physical input."""
import hashlib
from pathlib import Path
import sys

path, pid = sys.argv[1:]
header, *events = Path(path).read_text().splitlines()
digest = hashlib.sha256(Path('example/rating.gd').read_bytes()).hexdigest()
if header != f'{pid} {digest}':
    raise SystemExit('Wrong rating script or process')

active = set()
ratings = []
phases = []
for line in events:
    phase, value = line.split()
    phases.append(phase)
    n = int(value)
    if phase == 'down' and n not in active:
        active.add(n)
    elif phase == 'up' and n in active:
        active.remove(n)
    elif phase == 'star':
        ratings.append((n, len(active)))
    else:
        raise SystemExit(f'Unexpected contact: {line}')
if phases != 'down star down star up up down star up down star up'.split():
    raise SystemExit(f'Unexpected gesture order: {phases}')
if active or ratings != [(1, 1), (5, 2), (2, 1), (4, 1)]:
    raise SystemExit(f'Expected 1, 5 with overlap then 2, 4; got {ratings}, still down: {active}')
print('PASS rating events and contact overlap', ratings)
