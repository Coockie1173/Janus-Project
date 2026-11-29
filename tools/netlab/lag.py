#!/usr/bin/env python3
# tools/netlab/lag.py A B: how late each console shows the other's turning, from GE_NETTRACE's wall clock
# (one player's own yaw against the other console's copy of it, the delay that lines them up best),
# and how far the copy strays from the real yaw at that delay (jerkiness: what's left over)
import re, sys, math, bisect

LINE = re.compile(r'nettrace: frame (\d+): (own|other) \S+ at \S+ \S+ \S+, yaw (\S+), pitch \S+ holds \S+ wall (\S+)')

def series(name, who):
    t, y = [], []
    for l in open(name + '/run.log', errors='replace'):
        m = LINE.search(l)
        if m and m[2] == who:
            t.append(float(m[4])); y.append(float(m[3]))
    for i in range(1, len(y)):  # unwrap
        while y[i] - y[i - 1] > math.pi: y[i] -= 2 * math.pi
        while y[i] - y[i - 1] < -math.pi: y[i] += 2 * math.pi
    return t, y

def at(t, y, x):
    i = bisect.bisect_left(t, x)
    if i <= 0 or i >= len(t): return None
    a = (x - t[i - 1]) / (t[i] - t[i - 1]) if t[i] > t[i - 1] else 0
    return y[i - 1] + (y[i] - y[i - 1]) * a

def lag(src, dst):
    st, sy = series(src, 'own'); dt, dy = series(dst, 'other')
    if len(st) < 100 or len(dt) < 100: return '%s -> %s: too little trace (%d own, %d other)' % (src, dst, len(st), len(dt))
    # only where the source turns
    pts = [(x, v) for x, v in zip(dt, dy)]
    best = None
    for ms in range(0, 1500, 2):
        err = n = 0
        for x, v in pts[::3]:
            s = at(st, sy, x - ms / 1000)
            if s is None: continue
            err += abs((v - s + math.pi) % (2 * math.pi) - math.pi); n += 1
        if n > 200 and (best is None or err / n < best[1]): best = (ms, err / n, n)
    if not best: return '%s -> %s: no overlap' % (src, dst)
    rate = (len(st) - 1) / (st[-1] - st[0]); rate2 = (len(dt) - 1) / (dt[-1] - dt[0])
    return '%s -> %s: shown %d ms late, %.4f rad off on average after that (%d samples); own %.0f/s, copy %.0f/s' % (
        src, dst, best[0], best[1], best[2], rate, rate2)

a, b = sys.argv[1], sys.argv[2]
print(lag(b, a)); print(lag(a, b))
