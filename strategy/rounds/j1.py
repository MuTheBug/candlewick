# twenty-second search (PROTOCOL22.md, rule 2): the readings of twelve schools of chart reading, by the textbook, for every coin of the app's universe every 4 hours, on three time scales each. Choosing years only.
# usage: UNI=all j1.py make K (once for K = 1, 2; needs data/e1_K.npz of rounds/e1.py -> /dev/shm/j1_K_F.npy, j1_K.npz) | j1.py cut (every reading again with the future cut off)
# prices are logs; u: the coin's usual daily move; q: the step of 4 hours that closes at hour 4 q + 3 of the arrays, which start at 00:00 UTC. What is drawn on a chart counts from the hour it could be drawn: a swing point once it is confirmed, a bar once it is closed
import os, sys, time; os.environ.setdefault("UNI", "all"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, numba as nb
from concurrent.futures import ThreadPoolExecutor
D = "data/new"; R = "/dev/shm/j1"; T0 = pd.Timestamp("2020-01-01"); WARM = 24 * 240
BARS = (1, 4, 24); PROFILES = (24, 168, 720); SWINGS = (1., 2.5, 6.); BOXES = (.25, .5, 1.); FANS = (720, 2160, 4320); FLOWS = (4, 24, 72, 240)
jit = nb.njit(cache=True, nogil=True)

@jit
def bars(c, h, l, v, k):      # bars of k hours by the clock: high, low, close, turnover; nan where the coin did not trade
    n = len(c) // k; H = np.full(n, np.nan); L = np.full(n, np.nan); C = np.full(n, np.nan); V = np.zeros(n)
    for m in range(n):
        for t in range(m * k, m * k + k):
            if c[t] == c[t]:
                C[m] = c[t]; H[m] = h[t] if not H[m] == H[m] else max(H[m], h[t]); L[m] = l[t] if not L[m] == L[m] else min(L[m], l[t]); V[m] += v[t]
    return H, L, C, V

@jit
def clip(x, a): return min(max(x, -a), a)

SMC = ["structure", "change of character", "break of structure", "in a fair value gap", "nearest gap", "at an order block", "liquidity sweep", "discount against premium", "optimal entry", "equal highs against lows", "displacement"]
@jit
def smc(c, h, l, v, u, k):      # swing points: higher (lower) than two bars on each side
    H, L, C, V = bars(c, h, l, v, k); n4 = len(c) // 4; o = np.full((n4, 11), np.nan); s = 0; atr = np.nan; seen = 0; m = 0; cho = bos = swp = dis = 0.; d6 = .5 ** (1 / 6); d3 = .5 ** (1 / 3)
    sh = sh0 = sl = sl0 = np.nan; shi = sli = 0; shb = slb = True; il = ih = np.nan; bl = bh = np.nan; al = ah = np.nan; bo = be = False      # il, ih: the leg behind the last break; bl..bh: bullish order block, al..ah: bearish one; bo, be: do they still hold
    glo = np.zeros((2, 8)); ghi = np.zeros((2, 8)); gn = np.zeros(2, np.int64)      # the open gaps: 0 bullish, 1 bearish
    for q in range(n4):
        t = 4 * q + 3
        while (m + 1) * k - 1 <= t:
            if not C[m] == C[m]: m += 1; continue
            if m < 1 or not C[m - 1] == C[m - 1]: seen = 1; s = 0; sh = sl = np.nan; shb = slb = True; bo = be = False; gn[:] = 0; atr = np.nan; m += 1; continue
            p = C[m - 1]; tr = max(H[m], p) - min(L[m], p); old = atr; atr = tr if not atr == atr else atr + (tr - atr) / 14; seen += 1; cho *= d6; bos *= d6; swp *= d6; dis *= d3
            if seen > 5:
                e = m - 2
                if H[e] > max(H[e - 1], H[e - 2]) and H[e] >= max(H[m], H[m - 1]): sh0 = sh; sh = H[e]; shi = e; shb = C[m] > sh or C[m - 1] > sh
                if L[e] < min(L[e - 1], L[e - 2]) and L[e] <= min(L[m], L[m - 1]): sl0 = sl; sl = L[e]; sli = e; slb = C[m] < sl or C[m - 1] < sl
            if not slb and L[m] < sl and C[m] > sl: swp += 1
            if not shb and H[m] > sh and C[m] < sh: swp -= 1
            if not shb and C[m] > sh:
                shb = True; j = shi
                for i in range(shi, m + 1):
                    if L[i] <= L[j]: j = i
                il = L[j]; ih = H[m]
                for i in range(j, max(j - 10, 0), -1):
                    if C[i] < C[i - 1]: bl = L[i]; bh = H[i]; bo = True; break
                if s == 1: bos = 1.
                else: cho = 1.
                s = 1
            if not slb and C[m] < sl:
                slb = True; j = sli
                for i in range(sli, m + 1):
                    if H[i] >= H[j]: j = i
                ih = H[j]; il = L[m]
                for i in range(j, max(j - 10, 0), -1):
                    if C[i] > C[i - 1]: al = L[i]; ah = H[i]; be = True; break
                if s == -1: bos = -1.
                else: cho = -1.
                s = -1
            if s == 1: ih = max(ih, H[m])
            if s == -1: il = min(il, L[m])
            if bo and C[m] < bl: bo = False
            if be and C[m] > ah: be = False
            for w in (0, 1):      # gaps traded through are gone
                x = 0
                for i in range(gn[w]):
                    if (L[m] > glo[0, i]) if w == 0 else (H[m] < ghi[1, i]): glo[w, x] = glo[w, i]; ghi[w, x] = ghi[w, i]; x += 1
                gn[w] = x
            if seen > 3:
                for w in (0, 1):
                    a, b = (H[m - 2], L[m]) if w == 0 else (H[m], L[m - 2])
                    if b > a:
                        if gn[w] == 8: glo[w, :7] = glo[w, 1:]; ghi[w, :7] = ghi[w, 1:]; gn[w] = 7
                        glo[w, gn[w]] = a; ghi[w, gn[w]] = b; gn[w] += 1
            if old == old and abs(C[m] - p) > 1.5 * old: dis = 1. if C[m] > p else -1.
            m += 1
        p = c[t]
        if not p == p or seen < 30 or not sh == sh or not sl == sl or not sh0 == sh0 or not sl0 == sl0 or not atr > 0: continue
        r = o[q]; r[0] = s; r[1] = cho; r[2] = bos; x = 0.; up = dn = 5 * atr
        for w in (0, 1):
            for i in range(gn[w]):
                if glo[w, i] <= p <= ghi[w, i]: x += 1. if w == 0 else -1.
                elif glo[w, i] > p: up = min(up, glo[w, i] - p)
                else: dn = min(dn, p - ghi[w, i])
        r[3] = clip(x, 1.); r[4] = (dn - up) / (dn + up + 1e-12); r[5] = (1. if bo and bl <= p <= bh + .25 * atr else 0.) - (1. if be and al - .25 * atr <= p <= ah else 0.); r[6] = clip(swp, 2.); hi = -1e9; lo = 1e9
        for i in range(max(m - 20, 0), m):
            if C[i] == C[i]: hi = max(hi, H[i]); lo = min(lo, L[i])
        r[7] = clip(.5 - (p - lo) / (hi - lo + 1e-12), 1.); x = ih - il; r[8] = 0. if not x > 0 else (1. if s == 1 and .62 <= (ih - p) / x <= .79 else -1. if s == -1 and .62 <= (p - il) / x <= .79 else 0.)
        r[9] = (np.exp(-(sh - p) / (3 * atr)) if abs(sh - sh0) < .15 * atr and p < min(sh, sh0) and not shb else 0.) - (np.exp(-(p - sl) / (3 * atr)) if abs(sl - sl0) < .15 * atr and p > max(sl, sl0) and not slb else 0.); r[10] = dis
    return o

@jit
def judas(c, h, l):      # the range of the Asian hours (00:00 to 07:00 UTC) is swept by London (07:00 to 11:00) and given back: the other way until 20:00
    n4 = len(c) // 4; o = np.full((n4, 1), np.nan); hi = lo = np.nan; s = 0.
    for t in range(4 * n4):
        d = (t + 1) % 24
        if d == 1: hi = lo = np.nan; s = 0.
        if c[t] == c[t]:
            if 1 <= d <= 7: hi = h[t] if not hi == hi else max(hi, h[t]); lo = l[t] if not lo == lo else min(lo, l[t])
            elif 8 <= d <= 11 and hi == hi:
                if h[t] > hi and c[t] < hi: s = -1.
                if l[t] < lo and c[t] > lo: s = 1.
        if d >= 20: s = 0.
        if t % 4 == 3 and c[t] == c[t]: o[t // 4, 0] = s
    return o

AMT = ["price against the point of control", "place in the value area", "outside value", "value moves", "value overlaps", "width of value", "volume at the price", "shape", "back into value (80% rule)", "poor high against poor low"]
@jit
def amt(c, h, l, v, u, W):      # volume by price over the last W hours, 50 steps; the value area holds 70% of it
    n4 = len(c) // 4; o = np.full((n4, 10), np.nan); B = 50; g = np.zeros(B); K = np.full((n4, 3), np.nan); st = 0
    for q in range(W // 4 - 1, n4):
        t = 4 * q + 3; p = c[t]; a = t - W + 1; hi = -1e9; lo = 1e9; good = 0
        if not p == p or not u[t] > 0: st = 0; continue
        for s in range(a, t + 1):
            if c[s] == c[s]: hi = max(hi, h[s]); lo = min(lo, l[s]); good += 1
        if good < .8 * W or hi - lo < 1e-9: st = 0; continue
        g[:] = 0.; z = (hi - lo) * (1 + 1e-9) / B; nt = nbo = 0
        for s in range(a, t + 1):
            if c[s] == c[s]:
                i, j = int((l[s] - lo) / z), int((h[s] - lo) / z); x = v[s] / (j - i + 1); nt += j == B - 1; nbo += i == 0
                for y in range(i, j + 1): g[y] += x
        tot = g.sum()
        if tot <= 0: st = 0; continue
        i = j = int(np.argmax(g)); poc = lo + (i + .5) * z; x = g[i]
        while x < .7 * tot:
            a1 = g[j + 1] if j + 1 < B else -1.; b1 = g[i - 1] if i > 0 else -1.
            if a1 >= b1: j += 1; x += a1
            else: i -= 1; x += b1
        val = lo + i * z; vah = lo + (j + 1) * z; K[q] = np.array([poc, val, vah]); e = u[t] * np.sqrt(W / 24.); r = o[q]; r[0] = clip((p - poc) / e, 4.); r[1] = clip((p - val) / (vah - val) - .5, 1.5); r[2] = clip((max(p - vah, 0.) - max(val - p, 0.)) / e, 3.); r[5] = (vah - val) / (hi - lo); r[6] = np.log((g[min(int((p - lo) / z), B - 1)] + .1 * tot / B) / (tot / B)); r[7] = (poc - lo) / (hi - lo) - .5; r[9] = np.log((1. + nt) / (1. + nbo)); f = q - W // 4
        if f < 2 or not K[f, 0] == K[f, 0]: st = 0; continue
        p0, l0, h0 = K[f, 0], K[f, 1], K[f, 2]; r[3] = clip((poc - p0) / e, 4.); r[4] = max(min(vah, h0) - max(val, l0), 0.) / min(vah - val, h0 - l0); c1 = c[t - 4]; c2 = c[t - 8]      # the profile before: the W hours before these
        if st == 1 and (p >= h0 or p < l0) or st == -1 and (p <= l0 or p > h0): st = 0
        if l0 <= p <= h0 and l0 <= c1 <= h0:
            if c2 < l0: st = 1
            elif c2 > h0: st = -1
        r[8] = st
    return o

DOW = ["trend", "how much higher or lower", "beyond the last swing", "swings in a row", "volume with the trend", "age of the trend"]
HAR = ["Gartley", "bat", "butterfly", "crab", "the best of the four", "AB = CD"]
WOL = ["active", "way to the target line", "wedge"]
FORK = ["place between the lines", "slope", "at the line with the slope", "outside", "place, Schiff"]
@jit
def off(x, a, b, tol): return 0. if a <= x <= b else (min(abs(x - a), abs(x - b)) / tol) ** 2
@jit
def shapes(rb, rc, rd, w):      # how well B, C and D sit where the pattern wants them, 0 to 1
    y = off(rc, .382, .886, .06); w[0] = np.exp(-y - off(rb, .618, .618, .05) - off(rd, .786, .786, .05)); w[1] = np.exp(-y - off(rb, .382, .5, .05) - off(rd, .886, .886, .05)); w[2] = np.exp(-y - off(rb, .786, .786, .05) - off(rd, 1.27, 1.414, .06)); w[3] = np.exp(-y - off(rb, .382, .618, .05) - off(rd, 1.618, 1.618, .08))
@jit
def swings(c, h, l, v, u, th):      # turning points: the price has come back from its extreme by th usual daily moves (by a close). P[0] the last one; then what Dow, the harmonic patterns, Wolfe and Andrews read from them
    n4 = len(c) // 4; o = np.full((n4, 20), np.nan); P = np.zeros(6); T = np.zeros(6); n = 0; d = 0; ex = op = np.nan; et = ot = 0; s = 0; since = 0; cnt = 0; w = np.zeros(4); y = np.zeros(4); Q = np.zeros(len(c) + 1); first = True
    for t in range(len(c)): Q[t + 1] = Q[t] + v[t]
    for t in range(4 * n4):
        p = c[t]
        if p == p and u[t] > 0:
            g = th * u[t]; new = False
            if first: ex = h[t]; op = l[t]; et = ot = t; first = False
            elif d == 0:      # ex: highest, op: lowest so far
                if h[t] > ex: ex = h[t]; et = t
                if l[t] < op: op = l[t]; ot = t
                if p <= ex - g: P[0] = ex; T[0] = et; n = 1; d = -1; ex = min(l[t], p); et = t; op = p; ot = t
                elif p >= op + g: P[0] = op; T[0] = ot; n = 1; d = 1; ex = max(h[t], p); et = t; op = p; ot = t
            else:
                x = h[t] if d == 1 else l[t]; z = l[t] if d == 1 else h[t]
                if d * (x - ex) > 0: ex = x; et = t; op = p; ot = t      # op: the furthest back since the extreme
                elif d * (z - op) < 0: op = z; ot = t
                if d * (ex - p) >= g:
                    P[1:] = P[:-1].copy(); T[1:] = T[:-1].copy(); P[0] = ex; T[0] = et; n += 1; new = True; d = -d
                    if ot > et: ex = op; et = ot
                    else: ex = p; et = t
                    op = p; ot = t
            if n >= 4:
                H1, H0, L1, L0 = (P[0], P[2], P[1], P[3]) if d == -1 else (P[1], P[3], P[0], P[2]); old = s
                if new:
                    up = P[0] > P[2]; cnt = (max(cnt, 0) + 1) if up else (min(cnt, 0) - 1)
                    if H1 > H0 and L1 > L0: s = 1
                    if H1 < H0 and L1 < L0: s = -1
                if p > H1 and L1 > L0: s = 1
                if p < L1 and H1 < H0: s = -1
                if s != old: since = t
        if t % 4 != 3 or not p == p or not u[t] > 0 or n < 5: continue
        r = o[t // 4]; g = th * u[t]; H1, H0, L1, L0 = (P[0], P[2], P[1], P[3]) if d == -1 else (P[1], P[3], P[0], P[2])
        r[0] = s; r[1] = clip((H1 - H0 + L1 - L0) / (2 * g), 3.); r[2] = clip((max(p - H1, 0.) - max(L1 - p, 0.)) / g, 2.); r[3] = clip(cnt, 6.); a = (Q[int(T[0]) + 1] - Q[int(T[1]) + 1]) / max(T[0] - T[1], 1.); b = (Q[int(T[1]) + 1] - Q[int(T[2]) + 1]) / max(T[1] - T[2], 1.); a, b = (a, b) if d == -1 else (b, a); r[4] = s * clip(np.log((a + 1.) / (b + 1.)), 2.); r[5] = s * np.log1p((t - since) / 24.)
        # harmonic patterns: X, A, B, C are the last four points and D is being made; or D is the last point and the price has begun to turn from it
        sg = -d; y[:] = 0.; ab = 0.; XA = P[2] - P[3]; AB = P[2] - P[1]
        if XA != 0 and AB != 0: shapes(AB / XA, (P[0] - P[1]) / AB, (P[2] - ex) / XA, w); y[:] = sg * w; ab = sg * np.exp(-((P[0] - ex) / AB - 1) ** 2 / .0049)
        XA = P[3] - P[4]; AB = P[3] - P[2]
        if XA != 0 and AB != 0 and P[3] != P[0]:
            f = max(1 - max((p - P[0]) / (P[3] - P[0]), 0.) / .618, 0.); shapes(AB / XA, (P[1] - P[2]) / AB, (P[3] - P[0]) / XA, w)
            for i in range(4):
                if w[i] * f > abs(y[i]): y[i] = d * w[i] * f
            x = np.exp(-((P[1] - P[0]) / AB - 1) ** 2 / .0049) * f
            if x > abs(ab): ab = d * x
        r[6:10] = y; i = int(np.argmax(np.abs(y))); r[10] = y[i]; r[11] = ab
        # Wolfe: points 1 to 4 are the last four and 5 is being made beyond the line 1-3; or 5 is the last point. Until the line 1-4 is reached
        r[12] = r[13] = r[14] = 0.
        for k in (0, 1):
            p1, p2, p3, p4 = P[3 + k], P[2 + k], P[1 + k], P[k]; t1, t2, t3, t4 = T[3 + k], T[2 + k], T[1 + k], T[k]; z = 1. if (d == -1) == (k == 0) else -1.; five, tf = (ex, float(et)) if k == 0 else (P[0], T[0])      # z = 1: bullish, 1, 3 and 5 are lows
            if z * (p3 - p1) < 0 and z * (p4 - p2) < 0 and z * (p4 - p1) > 0 and t3 > t1 and t4 > t1:
                line = p1 + (p3 - p1) * (tf - t1) / (t3 - t1); goal = p1 + (p4 - p1) * (t - t1) / (t4 - t1)
                if z * (five - line) < 0 and z * (goal - p) > 0 and z * (p - five) >= 0 and (k == 0 or z * (p1 + (p4 - p1) * (et - t1) / (t4 - t1) - ex) > 0):
                    s13 = (p3 - p1) / (t3 - t1); s24 = (p4 - p2) / max(t4 - t2, 1.); r[12] = z; r[13] = clip((goal - p) / g, 4.); r[14] = z * clip(z * (s13 - s24) / (abs(s13) + abs(s24) + 1e-12), 1.); break
        # Andrews: from the third last point through the middle of the last two
        a0, a1, a2 = P[2], P[1], P[0]; t0, t1, t2 = T[2], T[1], T[0]; mt = (t1 + t2) / 2; mp = (a1 + a2) / 2; sl = (mp - a0) / max(mt - t0, 1.); wide = abs(a1 - (a0 + sl * (t1 - t0)))
        if wide > 1e-6:
            x = clip((p - (a0 + sl * (t - t0))) / wide, 3.); r[15] = x; r[16] = clip(sl * 24 / u[t], 2.); r[17] = (1. if sl > 0 else -1.) * (max(1 - abs(abs(x) - 1) / .4, 0.) if x * sl < 0 else 0.); r[18] = clip(max(x - 1, 0.) - max(-x - 1, 0.), 2.); b0 = (a0 + a1) / 2; tb = (t0 + t1) / 2; s2 = (mp - b0) / max(mt - tb, 1.); w2 = abs(a1 - (b0 + s2 * (t1 - tb))); r[19] = clip((p - (b0 + s2 * (t - tb))) / max(w2, .25 * wide), 3.)
    return o

GANN = ["against the rising 1x1", "against the falling 1x1", "place against the half", "nearest eighth", "time cycle", "angle from the low"]
@jit
def edge(x, w, up):      # highest (lowest) of the last w hours and the hours since then
    n = len(x); o = np.full(n, np.nan); g = np.full(n, np.nan); q = np.zeros(n, np.int64); a = 0; b = 0
    for t in range(n):
        if x[t] == x[t]:
            while b > a and ((x[q[b - 1]] <= x[t]) if up else (x[q[b - 1]] >= x[t])): b -= 1
            q[b] = t; b += 1
        while b > a and q[a] <= t - w: a += 1
        if b > a: o[t] = x[q[a]]; g[t] = t - q[a]
    return o, g
@jit
def cycle(d):
    o = 0.
    for n in (30., 45., 60., 90., 120., 144., 180.): o = max(o, np.exp(-(d - n) ** 2))
    return o
@jit
def gann(c, h, l, u, W):      # 1x1: the slope that crosses a usual range of W days in W days
    n4 = len(c) // 4; o = np.full((n4, 7), np.nan); hi, sh = edge(h, W, True); lo, sl = edge(l, W, False); days = W / 24.; lev = np.array([0., .125, .25, 1 / 3, .375, .5, .625, 2 / 3, .75, .875, 1.])
    first = 0
    while first < len(c) and not c[first] == c[first]: first += 1
    for q in range(n4):
        t = 4 * q + 3; p = c[t]
        if t - first < W // 2 or not p == p or not u[t] > 0 or not hi[t] > lo[t]: continue
        e = u[t] * np.sqrt(days); s1 = 1.6 * u[t] / np.sqrt(days); dh = sh[t] / 24.; dl = sl[t] / 24.; r = o[q]; r[0] = clip((p - lo[t] - s1 * dl) / e, 3.); r[1] = clip((p - hi[t] + s1 * dh) / e, 3.); x = (p - lo[t]) / (hi[t] - lo[t]); r[2] = x - .5; j = int(np.argmin(np.abs(lev - x))); r[3] = clip((lev[j] - x) / .0625, 1.); back = c[t - 240] if t >= 240 else np.nan
        r[4] = (0. if not back == back else -np.sign(p - back) * max(cycle(dh), cycle(dl))); r[5] = clip(np.log2(max(p - lo[t], 1e-9) / max(dl, .25) / s1), 3.); a = np.exp(lo[t]); k = 10. ** (2 - np.floor(np.log10(a))); x = 2 * (np.sqrt(np.exp(p) * k) - np.sqrt(a * k)); x = x - np.floor(x); r[6] = 1. if x < .15 else -1. if x > .85 else 0.      # square of nine: quarter turns from the low
    return o

VSA = ["no demand, no supply", "stopping volume", "climax", "upthrust, shakeout", "test", "effort to rise or fall", "effort without result", "all signals"]
@jit
def vsa(c, h, l, v, u, k):      # each signal +1 (strength) or -1 (weakness) on its bar, half as much three bars later
    H, L, C, V = bars(c, h, l, v, k); n4 = len(c) // 4; o = np.full((n4, 8), np.nan); s = np.zeros(7); m = 0; seen = 0; f = .5 ** (1 / 3)
    for q in range(n4):
        t = 4 * q + 3
        while (m + 1) * k - 1 <= t:
            if not C[m] == C[m]: seen = 0; s[:] = 0.; m += 1; continue
            seen += 1; s *= f
            if seen > 21:
                ar = av = 0.; low = 1e9; high = -1e9
                for i in range(m - 20, m): ar += H[i] - L[i]; av += V[i]; low = min(low, C[i]); high = max(high, C[i])
                ar /= 20; av /= 20; g = H[m] - L[m]; y = (C[m] - L[m]) / g if g > 0 else .5; d = C[m] - C[m - 1]; x = V[m]; up = max(H[m - 1], H[m - 2], H[m - 3], H[m - 4], H[m - 5]); dn = min(L[m - 1], L[m - 2], L[m - 3], L[m - 4], L[m - 5]); little = x < min(V[m - 1], V[m - 2])
                if ar > 0 and av > 0:
                    if g < .75 * ar and little and d != 0: s[0] += -1. if d > 0 else 1.
                    if x > 2 * av: s[1] += (1. if d < 0 and y > .5 else 0.) - (1. if d > 0 and y < .5 else 0.)
                    if x > 2.5 * av and g > 1.75 * ar: s[2] += (1. if d < 0 and C[m] <= low else 0.) - (1. if d > 0 and C[m] >= high else 0.)
                    if x > av and g > ar: s[3] += (1. if L[m] < dn and y > .7 else 0.) - (1. if H[m] > up and y < .3 else 0.)
                    if x < .75 * av: s[4] += (1. if L[m] < L[m - 1] and y > .5 and d <= 0 else 0.) - (1. if H[m] > H[m - 1] and y < .5 and d >= 0 else 0.)
                    if x > 1.3 * av and g > 1.3 * ar: s[5] += (1. if d > 0 and y > .7 else 0.) - (1. if d < 0 and y < .3 else 0.)
                    if x > 1.5 * av and g < .8 * ar: s[6] -= np.sign(C[m] - C[m - 5])
            m += 1
        if c[t] == c[t] and seen > 25: o[q, :7] = s; o[q, 7] = s.sum()
    return o

ICH = ["price against the cloud", "Tenkan against Kijun", "Tenkan crosses Kijun", "price against Kijun", "cloud ahead", "cloud thickness", "Chikou", "all agree"]
@jit
def ichimoku(c, h, l, v, u, k):
    H, L, C, V = bars(c, h, l, v, k); n = len(C); n4 = len(c) // 4; o = np.full((n4, 8), np.nan); T, K, S = np.full(n, np.nan), np.full(n, np.nan), np.full(n, np.nan)
    for w, x in ((9, T), (26, K), (52, S)): a, _ = edge(H, w, True); b, _ = edge(L, w, False); x[w - 1:] = ((a + b) / 2)[w - 1:]
    x = np.zeros(n); z = 0.
    for m in range(1, n):
        z *= .5 ** (1 / 6)
        if K[m] == K[m] and K[m - 1] == K[m - 1] and T[m] == T[m]:
            if T[m] > K[m] and T[m - 1] <= K[m - 1]: z = 1.
            if T[m] < K[m] and T[m - 1] >= K[m - 1]: z = -1.
        x[m] = z
    for q in range(n4):
        t = 4 * q + 3; m = (t + 1) // k - 1; p = c[t]
        if m < 78 or not p == p or not u[t] > 0: continue
        a, b = (T[m - 26] + K[m - 26]) / 2, S[m - 26]
        if not a == a or not b == b or not T[m] == T[m] or not C[m - 26] == C[m - 26]: continue
        e = u[t] * np.sqrt(k / 24.); r = o[q]; hi, lo = max(a, b), min(a, b); r[0] = clip((p - hi if p > hi else p - lo if p < lo else 0.) / e, 8.); r[1] = clip((T[m] - K[m]) / e, 6.); r[2] = x[m]; r[3] = clip((p - K[m]) / e, 6.); r[4] = clip(((T[m] + K[m]) / 2 - S[m]) / e, 6.); r[5] = min((hi - lo) / e, 8.); r[6] = clip((p - C[m - 26]) / (e * 26 ** .5), 4.); r[7] = (np.sign(r[0]) + np.sign(r[1]) + np.sign(r[3]) + np.sign(r[4]) + np.sign(r[6])) / 5
    return o

PNF = ["height of the column", "signal", "fresh signal", "triple top or bottom", "tops and bottoms rise", "way to the counted target", "columns in 10 days", "against the 45 degree line"]
@jit
def pnf(c, u, beta):      # crosses and noughts on hourly closes, a box is beta usual daily moves as of the column's start, three boxes turn it
    n4 = len(c) // 4; o = np.full((n4, 8), np.nan); top = np.zeros(24); bot = np.zeros(24); at = np.zeros(200); nc = 0; d = 0; hi = lo = np.nan; box = np.nan; s = 0; when = 0; tri = 0.; f = .5 ** (1 / 48.)      # top, bot: the columns before, the last one first
    for t in range(4 * n4):
        p = c[t]; tri *= f
        if p == p and u[t] > 0:
            if d == 0:
                if not hi == hi: hi = lo = p; box = beta * u[t]
                if p >= lo + box: d = 1; hi = lo + box * np.floor((p - lo) / box)
                elif p <= hi - box: d = -1; lo = hi - box * np.floor((hi - p) / box)
            else:
                turn = False
                if d == 1:
                    if p >= hi + box: hi += box * np.floor((p - hi) / box)
                    elif p <= hi - 3 * box: turn = True
                else:
                    if p <= lo - box: lo -= box * np.floor((lo - p) / box)
                    elif p >= lo + 3 * box: turn = True
                if turn:
                    top[1:] = top[:-1].copy(); bot[1:] = bot[:-1].copy(); top[0] = hi; bot[0] = lo; at[1:] = at[:-1].copy(); at[0] = t; nc += 1; box = beta * u[t]
                    if d == 1: d = -1; lo = hi - box * max(np.floor((hi - p) / box), 3.); hi = hi - box
                    else: d = 1; hi = lo + box * max(np.floor((p - lo) / box), 3.); lo = lo + box
                if nc >= 4:      # columns before: 0 the other kind, 1 the same kind, 3 the same kind again
                    if d == 1 and hi >= top[1] + .999999 * box:
                        if s != 1 or turn: when = t
                        if s != 1 and abs(top[1] - top[3]) <= box: tri = 1.
                        s = 1
                    if d == -1 and lo <= bot[1] - .999999 * box:
                        if s != -1 or turn: when = t
                        if s != -1 and abs(bot[1] - bot[3]) <= box: tri = -1.
                        s = -1
        if t % 4 != 3 or not p == p or nc < 12: continue
        r = o[t // 4]; r[0] = d * min((hi - lo) / box, 20.) / 10; r[1] = s; r[2] = s * f ** (t - when); r[3] = tri; r[4] = (np.sign(top[0] - top[2]) + np.sign(bot[0] - bot[2]) + np.sign(top[1] - top[3]) + np.sign(bot[1] - bot[3])) / 4
        a, b = (lo, hi) if (d == 1) == (s == 1) else (bot[0], top[0]); r[5] = 0. if s == 0 else clip(max(a + 3 * (b - a) - p, 0.) / (10 * box), 3.) if s == 1 else -clip(max(p - (b - 2 * (b - a)), 0.) / (10 * box), 3.); k = 0
        while k < min(nc, 200) and at[k] > t - 240: k += 1
        r[6] = np.log1p(k); j = int(np.argmin(bot[:min(nc, 20)])); i = int(np.argmax(top[:min(nc, 20)])); r[7] = clip((p - (bot[j] + box * (j + 1))) / (10 * box), 3.) if j > i else clip((p - (top[i] - box * (i + 1))) / (10 * box), 3.)      # from the older of the lowest low and the highest high of 20 columns, one box a column
    return o

REN = ["bricks in a row", "balance of 20 bricks", "pace", "time since the turn", "against the average brick", "turnover of rising against falling bricks"]
@jit
def renko(c, v, u, beta):      # bricks on hourly closes, beta usual daily moves as of the last turn; two bricks the other way turn it
    n4 = len(c) // 4; o = np.full((n4, 6), np.nan); D = np.zeros(20); W = np.zeros(20); at = np.zeros(400); nb_ = 0; d = 0; b = np.nan; br = np.nan; run = 0; turn = 0; ma = np.nan; acc = 0.
    for t in range(4 * n4):
        p = c[t]
        if p == p and u[t] > 0:
            acc += v[t]
            if not b == b: b = p; br = beta * u[t]
            k = 0; g = d
            if d >= 0 and p >= b + br: k = int((p - b) / br); g = 1
            elif d <= 0 and p <= b - br: k = int((b - p) / br); g = -1
            elif d == 1 and p <= b - 2 * br: g = -1; b -= br; k = int((b - p) / br)
            elif d == -1 and p >= b + 2 * br: g = 1; b += br; k = int((p - b) / br)
            if k > 0:
                k = min(k, 60)
                if g != d: run = 0; turn = t
                for _ in range(k):
                    b += g * br; ma = b if not ma == ma else ma + (b - ma) * 2 / 11; D[1:] = D[:-1].copy(); D[0] = g; W[1:] = W[:-1].copy(); W[0] = acc / k; at[1:] = at[:-1].copy(); at[0] = t; run += 1; nb_ += 1
                if g != d: br = beta * u[t]
                d = g; acc = 0.
        if t % 4 != 3 or not p == p or nb_ < 25: continue
        r = o[t // 4]; r[0] = d * min(run, 15) / 10; r[1] = D.mean(); a = e = 0
        while a < min(nb_, 400) and at[a] > t - 24: a += 1
        e = a
        while e < min(nb_, 400) and at[e] > t - 240: e += 1
        r[2] = np.log((a + .5) / (e / 10 + .5)); r[3] = d * np.log1p((t - turn) / 24.); r[4] = clip((b - ma) / br, 6.); x = y = 0.; i = j = 0
        for q in range(20):
            if D[q] > 0: x += W[q]; i += 1
            else: y += W[q]; j += 1
        r[5] = clip(np.log((x / i + 1.) / (y / j + 1.)), 3.) if i and j else 0.
    return o

FLOW = ["delta", "price against delta", "absorption", "delta with the price", "size of trades with the move", "where in the range they bought", "price against what buyers paid", "buyers paid more than sellers", "stacked imbalances"]
@jit
def flow(c, h, l, v, b, n, u, W):      # b: turnover bought at market; delta = bought less sold at market
    m = len(c); n4 = m // 4; o = np.full((n4, 9), np.nan); QD = np.zeros(m + 1); QV = np.zeros(m + 1); QN = np.zeros(m + 1); mu = 0.; va = 0.; k = 0; a = 1 - .5 ** (1 / 180.)
    for t in range(m): QD[t + 1] = QD[t] + 2 * b[t] - v[t]; QV[t + 1] = QV[t] + v[t]; QN[t + 1] = QN[t] + n[t]
    for q in range(W // 4 - 1, n4):
        t = 4 * q + 3; p = c[t]; f = t - W
        if not p == p or f < 0 or not c[f] == c[f] or not u[t] > 0: continue
        V = QV[t + 1] - QV[f + 1]
        if V <= 0: continue
        x = (QD[t + 1] - QD[f + 1]) / V; sd = np.sqrt(va); zd = clip((x - mu) / sd, 4.) if sd > 1e-6 else 0.; k += 1; g = max(a, 1. / k); y = x - mu; mu += g * y; va += g * (y * (x - mu) - va)      # usual: the last 30 days or so
        if k < 60: continue
        e = u[t] * np.sqrt(W / 24.); zp = clip((p - c[f]) / e, 4.); r = o[q]; r[0] = x; r[1] = zd - zp; r[2] = -zd * np.exp(-abs(zp)); r[3] = np.sign(zp) * min(abs(zp), abs(zd)) if zp * zd > 0 else 0.; w = max(t - 719, 0); s1 = V / max(QN[t + 1] - QN[f + 1], 1.); s2 = (QV[t + 1] - QV[w]) / max(QN[t + 1] - QN[w], 1.); r[4] = np.sign(zp) * clip(np.log((s1 + 1e-9) / (s2 + 1e-9)), 2.); hi = -1e9; lo = 1e9; A = 0.; S = 0.; Bp = 0.; Sp = 0.; bb = 0.; ss = 0.; st = 0
        for s in range(f + 1, t + 1):
            if c[s] == c[s]: hi = max(hi, h[s]); lo = min(lo, l[s])
        for s in range(f + 1, t + 1):
            if c[s] == c[s] and v[s] > 0:
                d = 2 * b[s] - v[s]; z = (c[s] - lo) / (hi - lo + 1e-12) - .5; A += d * z; S += abs(d)
                if d > 0: Bp += d * c[s]; bb += d
                else: Sp -= d * c[s]; ss -= d
                st += (d > .1 * v[s]) - (d < -.1 * v[s])
        r[5] = 2 * A / max(S, 1e-9); r[6] = clip((p - Bp / bb) / e, 4.) if bb > 0 else 0.; r[7] = clip((Bp / bb - Sp / ss) / e, 3.) if bb > 0 and ss > 0 else 0.; r[8] = st / W
    return o

def catalogue():      # (school, reading, scale) of every column, in the order of one()
    b = [f"{k} h" if k < 24 else "1 d" for k in BARS]; sw = [f"swings of {x:g}" for x in SWINGS]; N = [("SMC", x, s) for s in b for x in SMC] + [("SMC", "Asian range swept by London", "day")]
    N += [("market profile", x, s) for s in ("1 d", "7 d", "30 d") for x in AMT]
    for s in sw: N += [("Dow", x, s) for x in DOW] + [("harmonics", x, s) for x in HAR] + [("Wolfe", x, s) for x in WOL] + [("pitchfork", x, s) for x in FORK]
    for s in ("30 d", "90 d", "180 d"): N += [("Gann", x, s) for x in GANN] + ([("Gann", "square of nine", s)] if s == "90 d" else [])
    N += [("VSA", x, s) for s in b for x in VSA] + [("Ichimoku", x, s) for s in b for x in ICH] + [("point and figure", x, f"box {k:g}") for k in BOXES for x in PNF] + [("Renko", x, f"brick {k:g}") for k in BOXES for x in REN] + [("order flow", x, s) for s in ("4 h", "1 d", "3 d", "10 d") for x in FLOW]; return N
def one(c, h, l, v, b, n, u):      # all readings of one coin, one line every 4 hours
    O = [smc(c, h, l, v, u, k) for k in BARS] + [judas(c, h, l)] + [amt(c, h, l, v, u, W) for W in PROFILES] + [swings(c, h, l, v, u, x) for x in SWINGS]
    for W in FANS: g = gann(c, h, l, u, W); O.append(g if W == 2160 else g[:, :6])
    return np.concatenate(O + [vsa(c, h, l, v, u, k) for k in BARS] + [ichimoku(c, h, l, v, u, k) for k in BARS] + [pnf(c, u, k) for k in BOXES] + [renko(c, v, u, k) for k in BOXES] + [flow(c, h, l, v, b, n, u, W) for W in FLOWS], 1).astype(np.float32)
EXTRA = [("Dow", f"{x}", f"swings of {s:g}") for s in SWINGS for x in ("the averages' trend", "trend confirmed by the averages")] + [("Dow", "all three trends", "")] + [("point and figure", "bullish percent of the market", f"box {k:g}") for k in BOXES]
def candles(q):      # what is needed of a stretch, by coin: contiguous rows; the last one is the average coin
    z = dict(np.load(f"data/e1_{q}.npz", allow_pickle=True)); S = list(np.load(f"{D}/panel.npz", allow_pickle=True)["syms"]); ix = {s: i for i, s in enumerate(S)}; j = np.array([ix[s] for s in z["syms"]]); k = int((pd.Timestamp(z["t"][0]) - T0) // pd.Timedelta(hours=1)) - 1; a = max(0, k - WARM); k0 = k - a; assert a % 24 == 0 and k % 24 == 0; n = len(z["t"]); o = np.argsort(j); back = np.argsort(o)
    A = {f: np.asarray(np.load(f"{D}/h_{f}.npy", mmap_mode="r")[a:k + n][:, j[o]][:, back], np.float64) for f in ("c", "h", "l", "qv", "tb", "n")}; assert np.nanmax(np.abs(A["c"][k0:] / z["close"] - 1)) < 1e-5
    c = np.log(A["c"]); U = np.zeros(c.shape, bool); U[k0:] = z["U"]; U[:k0] = z["U"][0]; r = np.diff(c, axis=0, prepend=np.nan); m = np.nan_to_num(np.nanmean(np.where(U, r, np.nan), 1)); x = np.cumsum(m); vol = np.vstack([np.repeat(z["vol"][:1], k0, 0), z["vol"]]).astype(np.float64); first = vol[np.argmax(np.isfinite(vol) & (vol > 0), 0), np.arange(vol.shape[1])]; vol = np.where(np.isfinite(vol) & (vol > 0), vol, first)
    add = lambda y, e: np.ascontiguousarray(np.column_stack([y, e]).T); V, B, N = (np.nan_to_num(A[f]) for f in ("qv", "tb", "n")); usual = pd.Series(m).ewm(halflife=720, min_periods=200).std().bfill().values * 24 ** .5
    return z, k0, dict(c=add(c, x), h=add(np.log(A["h"]), x), l=add(np.log(A["l"]), x), v=add(V, (V * U).sum(1)), b=add(B, (B * U).sum(1)), n=add(N, (N * U).sum(1)), u=add(vol, usual))
def make(q):
    t0 = time.time(); z, k0, X = candles(q); N = catalogue(); n = len(z["t"]); print("candles", X["c"].shape, round(time.time() - t0), "s", flush=True)
    w = z["U"] & np.isfinite(z["mix"]) & (z["t"] >= np.datetime64(z["A"].item()))[:, None]; w[np.arange(n) % 4 != 3] = False; w[n - 49:] = False; t, i = np.nonzero(w); step = (t + k0) // 4; F = np.lib.format.open_memmap(f"{R}_{q}_F.npy", "w+", np.float32, (len(t), len(N) + len(EXTRA))); by = np.argsort(i, kind="stable"); cut = np.searchsorted(i[by], np.arange(X["c"].shape[0] + 1)); trend = [N.index(("Dow", "trend", f"swings of {s:g}")) for s in SWINGS]; sig = [N.index(("point and figure", "signal", f"box {k:g}")) for k in BOXES]; keep = {}
    def job(g):
        O = one(*(X[f][g] for f in ("c", "h", "l", "v", "b", "n", "u"))); assert O.shape[1] == len(N); r = by[cut[g]:cut[g + 1]] if g < len(cut) - 1 else by[:0]; F[r, :len(N)] = O[step[r]]
        if g in (int(z["btc"]), eth, X["c"].shape[0] - 1): keep[g] = O[:, trend].copy()
    eth = list(z["syms"]).index("ETHUSDT"); job(int(z["btc"])); print("one coin", round(time.time() - t0), "s", flush=True)
    with ThreadPoolExecutor(4) as ex: list(ex.map(job, range(X["c"].shape[0])))
    lead = np.nan_to_num(np.mean([keep[g] for g in keep], 0)); assert len(keep) == 3; m = len(N)      # Dow's averages: Bitcoin, Ether and the average coin
    for s in range(3): F[:, m + 2 * s] = lead[step, s]; F[:, m + 2 * s + 1] = F[:, trend[s]] * lead[step, s]
    F[:, m + 6] = np.mean([F[:, j] for j in trend], 0); hr = pd.factorize(t)[0]; cnt = np.bincount(hr)
    for s in range(3): x = np.nan_to_num(F[:, sig[s]]); F[:, m + 7 + s] = (np.bincount(hr, x) / cnt)[hr]
    F.flush(); import rounds.e1 as E1; Y = {f"y{H}": np.clip(E1.own(E1.ahead(z, H), z["U"])[t, i], -4, 4).astype(np.float32) for H in (4, 12, 24, 48)}; np.savez(f"{R}_{q}.npz", t=t, i=i, names=np.array([" | ".join(x) for x in N + EXTRA]), mix=E1.own(z["mix"], z["U"])[t, i].astype(np.float32), time=z["t"][t], **Y); print(q, F.shape, "missing", round(float(np.isnan(F[::50]).mean()), 4), "infinite", int(np.isinf(F[::7]).sum()), round(time.time() - t0), "s", flush=True)
def cut():      # everything after an hour taken away: each reading must stay what it was
    rng = np.random.default_rng(5)
    for q in (1, 2):
        z, k0, X = candles(q); P = np.load(f"{R}_{q}.npz", allow_pickle=True); F = np.load(f"{R}_{q}_F.npy", mmap_mode="r"); N = catalogue(); worst = np.zeros(len(N)); seen = 0
        for t in rng.choice(np.unique(P["t"]), 4, replace=False):
            e = t + k0 + 1; r = np.where(P["t"] == t)[0]; Y = {f: x[:, :e] for f, x in X.items()}
            def job(k): return one(*(np.ascontiguousarray(Y[f][P["i"][k]]) for f in ("c", "h", "l", "v", "b", "n", "u")))[-1]
            with ThreadPoolExecutor(4) as ex: O = np.array(list(ex.map(job, r)))
            A = np.asarray(F[r, :len(N)]); assert (np.isnan(A) == np.isnan(O)).all(), "missing in different places"; worst = np.fmax(worst, np.nanmax(np.abs(A - O) / (1 + np.abs(A)), 0)); seen += len(r)
        print(f"stretch {q}: {seen} coins and hours, {len(N)} readings with the future cut off; largest difference {worst.max():.1e} ({' | '.join(N[int(worst.argmax())])})", flush=True)
if __name__ == "__main__": t0 = time.time(); make(int(ARGS[1])) if ARGS[0] == "make" else cut(); print(round(time.time() - t0), "s")
