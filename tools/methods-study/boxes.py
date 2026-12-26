# Point and figure and Renko with their boxes on fixed price levels (multiples of the box size), as the
# app has them. The study's own versions (methods_b.py) count boxes from the first bar they see, so a
# history that starts elsewhere gives other signals; these agree from the first turn two histories share.
import math
import numpy as np
from numba import njit


@njit
def below(x, b): return math.floor(x / b + 1e-9) * b


@njit
def above(x, b): return math.ceil(x / b - 1e-9) * b


@njit
def pnf(x, box):
    """x: log closes (negated for shorts). -> double top, triple top (0/1), stop as a log level, state."""
    n = len(x); dt = np.zeros(n); tt = np.zeros(n); st = np.full(n, np.nan); state = np.zeros(n)
    tops = [0.0 for _ in range(0)]; bots = [0.0 for _ in range(0)]       # every column so far
    d = 0; ref = np.nan; b = 0.0; s = 0.0; fired = False
    for i in range(n):
        state[i] = s
        if not box[i] > 0: continue
        if d == 0:
            if ref != ref: ref = x[i]; b = box[i]
            elif x[i] - ref >= 3 * b: d = 1; tops.append(below(x[i], b)); bots.append(ref)
            elif ref - x[i] >= 3 * b: d = -1; tops.append(ref); bots.append(above(x[i], b))
            continue
        if d > 0 and x[i] >= tops[-1] + b: tops[-1] = below(x[i], b)
        elif d < 0 and x[i] <= bots[-1] - b: bots[-1] = above(x[i], b)
        elif d > 0 and x[i] <= tops[-1] - 3 * b:
            tops.append(tops[-1] - b); b = box[i]; bots.append(above(x[i], b)); d = -1; fired = False
        elif d < 0 and x[i] >= bots[-1] + 3 * b:
            bots.append(bots[-1] + b); b = box[i]; tops.append(below(x[i], b)); d = 1; fired = False
        c = len(tops)
        if not fired and c >= 3:
            if d < 0 and bots[-1] < bots[-3] - 1e-9: s = -1.0; fired = True
            if d > 0 and tops[-1] > tops[-3] + 1e-9:
                s = 1.0; fired = True; dt[i] = 1; st[i] = bots[-2] - b
                if c >= 5 and abs(tops[-3] - tops[-5]) <= 1.01 * b: tt[i] = 1
        state[i] = s
    return dt, tt, st, state


@njit
def renko(x, box):
    """-> breakout of the last 20 bricks (0/1), stop as a log level, state."""
    n = len(x); f = np.zeros(n); st = np.full(n, np.nan); state = np.zeros(n)
    br = [0.0 for _ in range(0)]; d = 0; b = 0.0; run = 0; s = 0.0
    for i in range(n):
        state[i] = s
        if not box[i] > 0: continue
        if len(br) == 0: b = box[i]; br.append(below(x[i], b)); continue
        L = br[-1]; flip = False
        if d >= 0 and x[i] >= L + b: nd = 1
        elif d <= 0 and x[i] <= L - b: nd = -1
        elif d > 0 and x[i] <= L - 2 * b: nd = -1; flip = True
        elif d < 0 and x[i] >= L + 2 * b: nd = 1; flip = True
        else: continue
        k = len(br); a = max(0, k - 20); hi = max(br[a:k]); lo = min(br[a:k]); lo10 = min(br[max(0, k - 10):k])
        start = L + nd * b if flip else L                                 # the turn itself uses up one brick
        if flip: b = box[i]; run = 0
        end = below(x[i], b) if nd > 0 else above(x[i], b); m = max(1, int(round(nd * (end - start) / b))); q = min(m, 400)
        for z in range(q - 1, -1, -1): br.append(end - nd * z * b * m / q)
        r0 = run; run += q; d = nd
        if len(br) >= 22:
            if end < lo - 1e-9: s = -1.0
            if end > hi + 1e-9:
                if s <= 0 or r0 == 0: f[i] = 1; st[i] = lo10 - 0.05 * b
                s = 1.0
        state[i] = s
    return f, st, state


def rule(c, box, which):
    """Both sides of a rule: bar indices, sides, stops in price, state. which: double top, triple top, breakout."""
    x = np.log(c); r = []
    for y in (x, -x):
        if which == 'breakout': f, st, s = renko(y, box)
        else: dt, tt, st, s = pnf(y, box); f = dt if which == 'double top' else tt
        r.append((f, st, s))
    d = r[0][0] - r[1][0]; i = np.flatnonzero(d); st = np.where(d[i] > 0, np.exp(r[0][1][i]), np.exp(-r[1][1][i]))
    return i, d[i], st, r[0][2]
