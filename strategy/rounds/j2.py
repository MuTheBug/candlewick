# twenty-second search (PROTOCOL22.md, rule 2): do the readings of rounds/j1.py say what the textbooks say? Drawn examples of each school, and plain formulas on made-up prices
import sys, os; os.environ.setdefault("UNI", "all"); sys.argv = sys.argv[:1]; import numpy as np, pandas as pd, rounds.j1 as J
rng = np.random.default_rng(1); u0 = .05; bad = 0; done = 0
def show(tag, got, want):
    global bad, done; ok = bool(want(np.asarray(got))); bad += not ok; done += 1; print("ok   " if ok else "WRONG", tag, np.round(got, 2))
def path(pts, low=True):      # straight lines through (hour, price) after a zigzag that comes down (up) to the first point
    a = []; x = pts[0][1]; s = 1 if low else -1; z = [x + s * .3 * (k % 2) for k in range(17)]
    for k in range(16): a += list(np.linspace(z[k], z[k + 1], 40, endpoint=False))
    t, p = pts[0]
    for h, y in pts[1:]: a += list(np.linspace(p, y, h - t, endpoint=False)); p = y; t = h
    a = np.array(a + [p]); n = -(-len(a) // 24) * 24; return np.r_[np.full(n - len(a), a[0]), a]
def hl(c, x=0.): p = np.r_[c[0], c[:-1]]; return np.maximum(c, p) + x, np.minimum(c, p) - x
def sw(c, th=1.): h, l = hl(c); return J.swings(c, h, l, np.full(len(c), 1e6), np.full(len(c), u0), th)[-1]
def five(b, cc, d, sg=1, turn=0.):
    X, A = 0., sg * .6; B = A - b * (A - X); C = B + cc * (A - B); E = A - d * (A - X); return path([(0, X), (60, A), (120, B), (180, C), (260, E)] + ([(280, E + turn * (A - E))] if turn else []), sg > 0)
for n, (b, d, k) in dict(Gartley=(.618, .786, 6), bat=(.45, .886, 7), butterfly=(.786, 1.3, 8), crab=(.5, 1.618, 9)).items():
    for sg in (1, -1): show(f"{n}, {'bullish' if sg == 1 else 'bearish'}, D reached", sw(five(b, .6, d, sg))[6:11], lambda g: sg * g[k - 6] > .8 and np.argmax(np.abs(g[:4])) == k - 6)
show("Gartley, a third of the way back up", sw(five(.618, .6, .786, 1, .3))[[6, 10]], lambda g: .3 < g[0] < .8); show("Gartley, D not there yet", sw(five(.618, .6, .5))[[6]], lambda g: abs(g[0]) < .2)
W = [(0, 0.), (40, .4), (100, -.15), (150, .25), (230, -.4)]
for sg in (1, -1):
    f = lambda e=[]: sw(path([(t, sg * p) for t, p in W + e], sg > 0))[12:15]; show(f"Wolfe, {'bullish' if sg > 0 else 'bearish'}, 5 beyond the line 1-3", f(), lambda g: g[0] == sg and sg * g[1] > 0); show("  turned", f([(260, -.2)]), lambda g: g[0] == sg and sg * g[1] > 0); show("  target line reached", f([(300, .6)]), lambda g: g[0] == 0); show("  reached and a little back", f([(300, .6), (304, .57)]), lambda g: g[0] == 0)
show("Dow, rising", sw(path([(0, 0.), (40, .4), (70, .2), (110, .6), (140, .4), (180, .8), (200, .65)]))[:6], lambda g: g[0] == 1 and g[1] > 0 and g[3] > 1); show("Dow, falling", sw(path([(0, 0.), (40, -.4), (70, -.2), (110, -.6), (140, -.4), (180, -.8), (200, -.65)], False))[:6], lambda g: g[0] == -1 and g[1] < 0 and g[3] < -1); show("Dow, rising, then under the last low", sw(path([(0, 0.), (40, .4), (70, .2), (110, .6), (140, .4), (180, .5), (260, .1)]))[:3], lambda g: g[2] < 0)
c = path([(0, 0.), (50, .5), (90, .3), (140, .6)]); g = sw(c); show("pitchfork: far above a rising fork", sw(path([(0, 0.), (50, .5), (90, .3), (110, .9)]))[15:20], lambda g: g[1] > 0 and g[0] > 1 and g[3] > 0)
a0, a1, a2, t1, t2 = 0., .5, .3, 50, 90; m = ((a1 + a2) / 2) / 70; T = 140; show("pitchfork: place by hand", [g[15], (.6 - m * T) / abs(a1 - m * t1)], lambda g: abs(g[0] - g[1]) < .02)
# smart money, hourly bars
def sm(c, x=.002, w=None): h, l = hl(c, x); (w(h, l) if w else None); return J.smc(c, h, l, np.full(len(c), 1e6), np.full(len(c), u0), 1)[-1]
up = [(0, 0.), (12, .1), (20, .05), (34, .16)]; show("structure broken upwards", sm(path(up))[:3], lambda g: g[0] == 1 and g[1] + g[2] > 0); show("  then under the last low: change of character", sm(path(up + [(42, .11), (50, .15), (70, .0)]))[:3], lambda g: g[0] == -1 and g[1] < 0)
c = path([(0, 0.), (24, .02), (25, .10), (26, .11), (40, .14), (52, .07)]); show("back in a bullish gap", sm(c)[[3]], lambda g: g[0] == 1); show("above it: the gap below is nearest", sm(c[:-24])[[3, 4]], lambda g: g[0] == 0)
def dip(h, l): l[-1] = -.02
c = path([(0, 0.), (12, .1), (28, .03), (40, .09), (44, .05)]); k = np.r_[c[:-1], .06]
def dip(h, l): l[-1] = .02
show("low under the last low, close above it: sweep", sm(k, .002, dip)[[6]], lambda g: g[0] > .8)
def pop(h, l): h[-1] = .2
show("high over the last high, close under it", sm(path([(0, 0.), (12, .1), (28, .03), (40, .09), (44, .07)]), .002, pop)[[6]], lambda g: g[0] < -.5)
show("deep in the leg: optimal entry, discount", sm(path([(0, 0.), (12, .1), (20, .05), (40, .25), (48, .11)]))[[7, 8]], lambda g: g[0] > .1 and g[1] == 1); show("equal highs above", sm(path([(0, 0.), (12, .1), (20, .05), (32, .1), (38, .08)]))[[9]], lambda g: g[0] > 0)
c = np.r_[path([(0, 0.), (40, .1)])[:-1], .16]; show("a jump: displacement", sm(c)[[10]], lambda g: g[0] == 1)
c = path([(0, 0.), (12, .1), (20, .05), (21, .045), (34, .16), (46, .048)]); show("back at the last falling bar before the rise: order block", sm(c)[[5]], lambda g: g[0] == 1)
c = np.zeros(48); h, l = c + .01, c - .01; h[24 + 8] = .03; o = J.judas(c, h, l)[:, 0]; show("Asian high swept in London, given back", o[6:12], lambda g: g[1] == 0 and g[2] == -1 and g[3] == -1 and g[5] == 0)
# market profile against a plain one
n = 24 * 60; c = np.cumsum(.01 * rng.standard_normal(n)); h, l = hl(c, .004); v = np.exp(rng.standard_normal(n)); u = np.full(n, u0); o = J.amt(c, h, l, v, u, 168); e = 0
for q in rng.choice(np.arange(100, n // 4), 40, replace=False):
    t = 4 * q + 3; s = np.arange(t - 167, t + 1); hi, lo = h[s].max(), l[s].min(); z = (hi - lo) * (1 + 1e-9) / 50; g = np.zeros(50)
    for i in s: a, b = int((l[i] - lo) / z), int((h[i] - lo) / z); g[a:b + 1] += v[i] / (b - a + 1)
    i = j = g.argmax(); poc = lo + (i + .5) * z
    while g[i:j + 1].sum() < .7 * g.sum():
        if j < 49 and (i == 0 or g[j + 1] >= g[i - 1]): j += 1
        else: i -= 1
    val, vah = lo + i * z, lo + (j + 1) * z; e = max(e, abs(np.clip((c[t] - poc) / (u0 * 7 ** .5), -4, 4) - o[q, 0]), abs(np.clip((c[t] - val) / (vah - val) - .5, -1.5, 1.5) - o[q, 1]), abs((vah - val) / (hi - lo) - o[q, 5]))
show("market profile: largest difference to a plain one", [e], lambda g: g[0] < 1e-9)
c = np.r_[np.tile([0., .02, 0., -.02], 84), np.full(156, -.1), np.full(12, 0.)]; h, l = hl(c, .001); show("back into value after a week below: 80% rule", J.amt(c, h, l, np.ones(len(c)), np.full(len(c), u0), 168)[-1, [8]], lambda g: g[0] == 1)
# Gann: straight up along the 1x1
W = 2160; s = 1.6 * u0 / 90 ** .5 / 24; c = np.r_[np.linspace(.3, 0, 1200), s * np.arange(1, 1201)]; g = J.gann(c, c, c, np.full(len(c), u0), W)[-1]; show("Gann: on the rising 1x1, angle 1x1", g[[0, 5]], lambda g: np.abs(g).max() < .02); show("Gann: hours since the low by hand (50 days), eighths", g[[3, 4]], lambda g: abs(g[0]) <= 1 and g[1] <= 0)
# volume spread: twenty usual bars, then the bar in question
def vs(bar, before=None, tr=0.):
    c = np.tile([0., .01], 20) + tr * np.arange(40); h, l = hl(c, .004); v = np.full(40, 100.); b = before or []
    for x in b + [bar]: c, h, l, v = np.r_[c, x[0]], np.r_[h, x[1]], np.r_[l, x[2]], np.r_[v, x[3]]
    k = -len(c) % 4; c, h, l, v = (np.r_[np.full(k, x[0]), x] for x in (c, h, l, v)); return J.vsa(c, h, l, v, np.full(len(c), u0), 1)[-1, :7]
show("no demand: narrow rising bar on little volume", vs((.013, .015, .009, 50.)), lambda g: g[0] < 0); show("no supply", vs((.007, .011, .005, 50.)), lambda g: g[0] > 0); show("stopping volume: down, much volume, close high", vs((.005, .012, -.03, 250.)), lambda g: g[1] > 0); show("selling climax", vs((-.06, .012, -.062, 300.)), lambda g: g[2] > 0); show("buying climax", vs((.08, .082, .008, 300.)), lambda g: g[2] < 0)
show("upthrust: new high, close low, much volume", vs((-.002, .04, -.004, 150.)), lambda g: g[3] < 0); show("shakeout", vs((.012, .014, -.03, 150.)), lambda g: g[3] > 0); show("test: down on little volume, close high", vs((.009, .011, -.01, 60.)), lambda g: g[4] > 0); show("effort to rise", vs((.04, .041, .008, 160.)), lambda g: g[5] > 0); show("effort without result after a rise", vs((.089, .09, .083, 200.), None, .002), lambda g: g[6] < 0)
# Ichimoku against pandas
n = 24 * 150; c = np.cumsum(.01 * rng.standard_normal(n)); h, l = hl(c, .004); g = J.ichimoku(c, h, l, np.ones(n), np.full(n, u0), 4); H, L, C = pd.Series(h).groupby(np.arange(n) // 4).max(), pd.Series(l).groupby(np.arange(n) // 4).min(), pd.Series(c[3::4]); mid = lambda w: (H.rolling(w).max() + L.rolling(w).min()) / 2; T, K, S = mid(9), mid(26), mid(52); A, B = ((T + K) / 2).shift(26), S.shift(26); e = u0 / 6 ** .5; top, bot = np.maximum(A, B), np.minimum(A, B)
P = np.column_stack([np.clip(np.where(C > top, C - top, np.where(C < bot, C - bot, 0)) / e, -8, 8), np.clip((T - K) / e, -6, 6), g[:, 2], np.clip((C - K) / e, -6, 6), np.clip(((T + K) / 2 - S) / e, -6, 6), np.minimum((top - bot) / e, 8), np.clip((C - C.shift(26)) / (e * 26 ** .5), -4, 4)]); k = np.isfinite(g[:, 0]); show("Ichimoku: largest difference to pandas", [np.abs(P[k] - g[k, :7]).max(), k.mean()], lambda g: g[0] < 1e-9 and g[1] > .8)
# point and figure and Renko against plain ones
n = 24 * 120; c = np.cumsum(.012 * rng.standard_normal(n)); u = np.full(n, u0); box = .5 * u0; g = J.pnf(c, u, .5); col = []; d = 0; lo = hi = c[0]; sig = np.zeros(n)
for t in range(n):
    p = c[t]
    if d == 0:
        if p >= lo + box: d = 1; hi = lo + box * np.floor((p - lo) / box)
        elif p <= hi - box: d = -1; lo = hi - box * np.floor((hi - p) / box)
    elif d == 1 and p >= hi + box: hi += box * np.floor((p - hi) / box)
    elif d == -1 and p <= lo - box: lo -= box * np.floor((lo - p) / box)
    elif d == 1 and p <= hi - 3 * box: col.append((d, lo, hi)); d = -1; lo, hi = hi - box * np.floor((hi - p) / box), hi - box
    elif d == -1 and p >= lo + 3 * box: col.append((d, lo, hi)); d = 1; lo, hi = lo + box, lo + box * np.floor((p - lo) / box)
    sig[t] = sig[t - 1] if t else 0
    if len(col) >= 4 and d == 1 and hi > col[-2][2] + .5 * box: sig[t] = 1
    if len(col) >= 4 and d == -1 and lo < col[-2][1] - .5 * box: sig[t] = -1
k = np.isfinite(g[:, 1]); show("point and figure: signal against a plain one", [np.abs(g[k, 1] - sig[3::4][k]).max(), k.mean(), np.abs(np.diff(sig)).sum() / 2], lambda g: g[0] == 0 and g[1] > .5 and g[2] > 5)
g = J.renko(c, np.ones(n), u, .5); B = [c[0]]; D = []; run = np.zeros(n)
for t in range(n):
    p = c[t]; last = D[-1] if D else 0
    while True:
        if last >= 0 and p >= B[-1] + box * (1 - 1e-12): B.append(B[-1] + box); D.append(1); last = 1
        elif last <= 0 and p <= B[-1] - box * (1 - 1e-12): B.append(B[-1] - box); D.append(-1); last = -1
        elif last == 1 and p <= B[-1] - 2 * box: B.append(B[-1] - 2 * box); D.append(-1); last = -1
        elif last == -1 and p >= B[-1] + 2 * box: B.append(B[-1] + 2 * box); D.append(1); last = 1
        else: break
    run[t] = np.mean(D[-20:]) if len(D) >= 25 else np.nan
k = np.isfinite(g[:, 1]); show("Renko: balance of 20 bricks against a plain one", [np.abs(g[k, 1] - run[3::4][k]).max(), k.mean()], lambda g: g[0] < 1e-9 and g[1] > .5)
# order flow against pandas
v = np.exp(rng.standard_normal(n)); b = v * rng.uniform(.2, .8, n); h, l = hl(c, .004); g = J.flow(c, h, l, v, b, np.full(n, 10.), u, 24); d = pd.Series(2 * b - v); V = pd.Series(v); x = (d.rolling(24).sum() / V.rolling(24).sum()).values[3::4]; k = np.isfinite(g[:, 0]); y = pd.Series(d > .1 * v).astype(float) - pd.Series(d < -.1 * v).astype(float); w = d.clip(lower=0); bp = ((w * c).rolling(24).sum() / w.rolling(24).sum()).values[3::4]; show("order flow: delta, stacked imbalances, price against what buyers paid", [np.abs(g[k, 0] - x[k]).max(), np.abs(g[k, 8] - y.rolling(24).mean().values[3::4][k]).max(), np.abs(g[k, 6] - np.clip((c[3::4] - bp) / u0, -4, 4)[k]).max()], lambda g: g.max() < 1e-9)
c = np.r_[c[-1] * np.ones(1200)]; v = np.ones(1200); b = np.where(np.arange(1200) % 50 < 25, .55, .45); b[-24:] = .9; h, l = hl(c, .001); show("heavy buying that does not move the price: absorption, against the buyers", J.flow(c, h, l, v, b, np.full(1200, 10.), np.full(1200, u0), 24)[-1, [0, 1, 2]], lambda g: g[0] > .5 and g[1] > 1 and g[2] < -1)
print(f"{done - bad} of {done} right")
