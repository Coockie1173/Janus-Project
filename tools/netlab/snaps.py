#!/usr/bin/env python3
# tools/netlab/snaps.py NAME [METRES]: how often NAME's own player is snapped on its own screen (GE_NETTRACE):
# frames where it moves more than METRES (0.25) at once, and how many of those go backwards
import re, sys, math

name = sys.argv[1]; most = float(sys.argv[2]) if len(sys.argv) > 2 else 0.25
LINE = re.compile(r'nettrace: frame (\d+): own \S+ at (\S+) (\S+) (\S+),')
p = []
for l in open(name + '/run.log', errors='replace'):
    m = LINE.search(l)
    if m: p.append((int(m[1]), float(m[2]), float(m[4])))
snaps = back = 0; prev = None; frames = 0; big = []
for a, b in zip(p, p[1:]):
    if b[0] == a[0]: continue
    frames += 1
    d = (b[1] - a[1], b[2] - a[2]); L = math.hypot(*d)
    if L > most:
        snaps += 1; big.append(L)
        if prev and d[0] * prev[0] + d[1] * prev[1] < 0: back += 1
    elif L > 1e-4: prev = d
big.sort()
print('%s: %d frames, %d snaps over %.2f m (%d backwards), biggest %s' % (
    name, frames, snaps, most, back, ', '.join('%.2f' % x for x in big[-5:])))
