# Detectors, part 2: Ichimoku, point and figure, Andrews' pitchfork, Wolfe waves, Renko and range
# bars, order flow. Same conventions as methods_a.py; P&F and Renko work on log prices.
import math
import numpy as np
from core import njit, zz, zz_new
from methods_a import last_swings


# ================================================================== 7. Ichimoku Kinko Hyo
ICHI = ('tk cross', 'cloud breakout', 'kijun bounce', 'three signals', 'edge to edge')


@njit
def ichi_states(c, ten, kij, spa, spb, base):
    """Tenkan against Kijun, side of the cloud, side of the Kijun, and the mean of five readings."""
    n = len(c); tk = np.zeros(n); cl = np.zeros(n); kj = np.zeros(n); sc = np.zeros(n)
    for i in range(n):
        if i < base or spb[i - base] != spb[i - base] or spa[i - base] != spa[i - base]:
            continue
        hi = max(spa[i - base], spb[i - base]); lo = min(spa[i - base], spb[i - base])
        tk[i] = np.sign(ten[i] - kij[i]); kj[i] = np.sign(c[i] - kij[i])
        cl[i] = 1.0 if c[i] > hi else (-1.0 if c[i] < lo else 0.0)
        sc[i] = (tk[i] + kj[i] + cl[i] + np.sign(c[i] - c[i - base]) + np.sign(spa[i] - spb[i])) / 5
    return tk, cl, kj, sc


@njit
def ichi(o, h, l, c, a, ten, kij, spa, spb, base, hh, S, ST, TG):
    n = len(c)
    for i in range(base + 1, n):
        x = a[i]; b = i - base
        if x != x or spb[b - 1] != spb[b - 1] or spa[b - 1] != spa[b - 1]:
            continue
        hi = max(spa[b], spb[b]); lo = min(spa[b], spb[b])
        ph = max(spa[b - 1], spb[b - 1]); pl = min(spa[b - 1], spb[b - 1])
        # Tenkan crosses the Kijun with the price above the cloud
        if ten[i] > kij[i] and ten[i - 1] <= kij[i - 1] and c[i] > hi:
            S[0, i] = 1; ST[0, i] = min(lo, kij[i]) - 0.1 * x; TG[0, i] = np.nan
        # out of the top of the cloud, Chikou free, the cloud ahead rising
        if c[i] > hi and c[i - 1] <= ph and c[i] > c[b] and spa[i] > spb[i]:
            S[1, i] = 1; ST[1, i] = lo - 0.1 * x; TG[1, i] = np.nan
        # dip to the Kijun in an uptrend
        if l[i] <= kij[i] and c[i] > kij[i] and l[i - 1] > kij[i - 1] and c[i] > hi and ten[i] >= kij[i]:
            S[2, i] = 1; ST[2, i] = kij[i] - 1.0 * x; TG[2, i] = hh[i] if hh[i] > c[i] else np.nan
        # all three: Tenkan over Kijun, price over the cloud, Chikou over the price
        now = ten[i] > kij[i] and c[i] > hi and c[i] > c[b]
        was = ten[i - 1] > kij[i - 1] and c[i - 1] > ph and c[i - 1] > c[b - 1]
        if now and not was:
            S[3, i] = 1; ST[3, i] = min(kij[i], hi) - 0.1 * x; TG[3, i] = np.nan
        # edge to edge: a close into the cloud from below aims for its top
        if c[i - 1] < pl and lo < c[i] < hi and hi - c[i] >= 1.0 * x:
            S[4, i] = 1; ST[4, i] = min(kij[i], lo) - 0.5 * x; TG[4, i] = hi


# ================================================================== 8. Point and figure
PNF = ('double top', 'triple top', 'ascending triple top', 'pullback', 'long tail')


@njit
def pnf(x, box, S, ST, TG, state):
    """x: log closes (negated for shorts); box: box size in log units, taken when a column starts.
    Three-box reversal. ST and TG come back as log levels."""
    n = len(x); MX = 6
    top = np.zeros(MX); bot = np.zeros(MX); cnt = 0; d = 0; ref = np.nan; b = 0.0; sg = 0.0; fired = False; ob = 0.0
    for i in range(n):
        state[i] = sg
        if box[i] != box[i] or box[i] <= 0:
            continue
        if d == 0:
            if ref != ref:
                ref = x[i]; b = box[i]
                continue
            k = math.floor(abs(x[i] - ref) / b)
            if k >= 3:
                d = 1 if x[i] > ref else -1
                top[-1] = ref + (k * b if d > 0 else 0.0); bot[-1] = ref - (k * b if d < 0 else 0.0); cnt = 1
            continue
        new = False; T = top[-1]; B = bot[-1]
        if d > 0:
            if x[i] >= T + b:
                top[-1] = T + math.floor((x[i] - T) / b) * b
            elif x[i] <= T - 3 * b:
                k = math.floor((T - x[i]) / b)
                top[:-1] = top[1:].copy(); bot[:-1] = bot[1:].copy()
                top[-1] = T - b; bot[-1] = T - k * b; d = -1; cnt += 1; new = True; b = box[i]
        else:
            if x[i] <= B - b:
                bot[-1] = B - math.floor((B - x[i]) / b) * b
            elif x[i] >= B + 3 * b:
                k = math.floor((x[i] - B) / b)
                top[:-1] = top[1:].copy(); bot[:-1] = bot[1:].copy()
                bot[-1] = B + b; top[-1] = B + k * b; d = 1; cnt += 1; new = True; ob = b; b = box[i]
        if new: fired = False
        e = 1e-9
        if d < 0 and cnt >= 3 and not fired and bot[-1] < bot[-3] - e:
            sg = -1.0; fired = True
        if d > 0:
            if new and cnt >= 5 and top[-2] - bot[-2] >= 14 * ob:
                S[4, i] = 1; ST[4, i] = bot[-2] - b; TG[4, i] = np.nan
            if new and cnt >= 5 and sg > 0 and bot[-2] > bot[-4] + e and not top[-1] > top[-3] + e:
                S[3, i] = 1; ST[3, i] = bot[-2] - b; TG[3, i] = np.nan
            if cnt >= 3 and not fired and top[-1] > top[-3] + e:
                fired = True; sg = 1.0
                tg = bot[-1] + 3 * (top[-1] - bot[-1])
                S[0, i] = 1; ST[0, i] = bot[-2] - b; TG[0, i] = tg
                if cnt >= 5:
                    if abs(top[-3] - top[-5]) <= 1.01 * b:
                        S[1, i] = 1; ST[1, i] = bot[-2] - b; TG[1, i] = tg
                    if top[-3] > top[-5] + e and bot[-2] > bot[-4] + e:
                        S[2, i] = 1; ST[2, i] = bot[-2] - b; TG[2, i] = tg
        state[i] = sg


# ================================================================== 9. Andrews' pitchfork
FORK = ('to the median', 'parallel bounce', 'median break', 'hagopian',
        'to the median (Schiff)', 'parallel bounce (Schiff)', 'median break (Schiff)', 'hagopian (Schiff)')


@njit
def fork(o, h, l, c, a, s, S, ST, TG, SL, slope, place):
    """slope: +1/-1 direction of the newest fork; place: where the close is between its outer lines,
    -1 lower line, 0 median, +1 upper line (clipped to +-2)."""
    n = len(c); zb, zp, zh = zz_new(n); m = 0
    act = False; t0 = t1 = t2 = 0; p0 = p1 = p2 = 0.0; up = False; born = 0
    b1 = np.zeros(2, np.bool_); b2 = np.zeros(2, np.bool_); b3 = np.zeros(2, np.bool_); tm = np.zeros(2, np.bool_)
    sl = np.zeros(2); mm = np.zeros(2); cen = 0.0
    for i in range(1, n):
        m, ch = zz(h, l, i, s, zb, zp, zh, m); x = a[i]
        if x != x:
            continue
        if ch and m >= 3 and abs(zp[m - 2] - zp[m - 3]) >= 2 * x:
            t0, t1, t2 = zb[m - 3], zb[m - 2], zb[m - 1]; p0, p1, p2 = zp[m - 3], zp[m - 2], zp[m - 1]
            up = not zh[m - 1]; act = True; born = i
            b1[:] = b2[:] = b3[:] = False; tm[:] = False
            cen = (t1 + t2) / 2; pm = (p1 + p2) / 2
            for g in range(2):
                hx = float(t0) if g == 0 else (t0 + t1) / 2
                hy = p0 if g == 0 else (p0 + p1) / 2
                sl[g] = (pm - hy) / (cen - hx) if cen > hx else np.nan
                mm[g] = pm
                for q in range(t2 + 1, i + 1):       # was the median already reached before we knew P2?
                    v = pm + sl[g] * (q - cen)
                    if l[q] <= v <= h[q]: tm[g] = True
        elif ch:
            act = False
        if act and i - born > 3 * (t2 - t0): act = False
        if not act:
            continue
        for g in range(2):
            w = sl[g]
            if w != w:
                continue
            ml = mm[g] + w * (i - cen); lp = p2 + w * (i - t2); op = p1 + w * (i - t1); r = 4 * g
            half = abs(op - lp) / 2
            if g == 0:
                slope[i] = 1.0 if w > 0 else -1.0
                place[i] = max(-2.0, min(2.0, (c[i] - ml) / half)) if half > 0 else 0.0
            if up:                                   # P0 low, P1 high, P2 low: the lower line runs through P2
                if i == born and c[i] < ml and not tm[g]:
                    S[r, i] = 1; ST[r, i] = p2 - 0.1 * x; TG[r, i] = ml; SL[r, i] = w
                if i > born and not b1[g] and l[i] <= lp:
                    b1[g] = True
                    if c[i] > lp and ml > c[i]:
                        S[r + 1, i] = 1; ST[r + 1, i] = l[i] - 0.5 * x; TG[r + 1, i] = ml; SL[r + 1, i] = w
                if i > born and not b2[g] and w > 0 and c[i] > ml and c[i - 1] <= ml - w:
                    b2[g] = True
                    if op > c[i]:
                        S[r + 2, i] = 1; ST[r + 2, i] = ml - 1.0 * x; TG[r + 2, i] = op; SL[r + 2, i] = w
            else:                                    # P0 high, P1 low, P2 high: a close above P2's line without
                if not b3[g] and not tm[g] and i > born and c[i] > lp:      # ever touching the median
                    b3[g] = True; lo = np.inf
                    for q in range(t2, i + 1): lo = min(lo, l[q])
                    S[r + 3, i] = 1; ST[r + 3, i] = lo - 0.1 * x; TG[r + 3, i] = c[i] + (lp - ml)
            if l[i] <= ml <= h[i]: tm[g] = True


# ================================================================== 10. Wolfe waves
WOLFE = ('strict', 'loose')


@njit
def wolfe(o, h, l, c, a, s, S, ST, TG, SL):
    """Longs: 1 low, 2 high, 3 lower low, 4 high below 2 but above 1, 5 a push through line 1-3 that
    closes back above it. Target: line 1-4. strict also asks the two lines to converge and waves
    1-3 and 2-4 to take similar time."""
    n = len(c); zb, zp, zh = zz_new(n); m = 0; act = False; st = False
    b1 = b3 = b4 = 0; p1 = p3 = p4 = 0.0; s13 = s14 = 0.0; pb = -1; lo = np.inf; ex = 0
    for i in range(n):
        m, ch = zz(h, l, i, s, zb, zp, zh, m); x = a[i]
        if x != x:
            continue
        if ch:
            act = False
            if m >= 4 and zh[m - 1]:
                b1, b2, b3, b4 = zb[m - 4], zb[m - 3], zb[m - 2], zb[m - 1]
                p1, p2, p3, p4 = zp[m - 4], zp[m - 3], zp[m - 2], zp[m - 1]
                if p3 < p1 and p4 < p2 and p4 > p1 and p2 - p1 >= 1.5 * x:
                    s13 = (p3 - p1) / (b3 - b1); s24 = (p4 - p2) / (b4 - b2); s14 = (p4 - p1) / (b4 - b1)
                    q = (b4 - b2) / (b3 - b1); st = s24 < s13 and 0.5 <= q <= 2.0
                    act = True; pb = -1; lo = np.inf; ex = i + 2 * (b4 - b1)
        if not act:
            continue
        ln = p1 + s13 * (i - b1)
        if i > ex or c[i] > p4:
            act = False
            continue
        if pb < 0 and l[i] < ln: pb = i
        if pb >= 0:
            lo = min(lo, l[i])
            if i - pb > 10: act = False
            elif c[i] > ln:
                act = False; t = p1 + s14 * (i - b1)
                if t > c[i] and lo < p3:
                    for k in range(2):
                        if k == 1 or st:
                            S[k, i] = 1; ST[k, i] = lo - 0.25 * x; TG[k, i] = t; SL[k, i] = s14


# ================================================================== 11. Renko and range bars
RENKO = ('brick flip', 'three bricks', 'brick breakout', 'brick pullback', 'range bar structure')


@njit
def renko(x, box, S, ST, TG, dirn, trend):
    """x: log closes (negated for shorts); box: brick size in log units, taken when the direction
    turns. A turn needs two bricks. ST comes back as a log level."""
    n = len(x); br = np.zeros(n * 4 + 8); k = 0; d = 0; L = np.nan; b = 0.0; run = 0; tr = 0.0
    for i in range(n):
        dirn[i] = d; trend[i] = tr
        if box[i] != box[i] or box[i] <= 0:
            continue
        if L != L:
            L = x[i]; b = box[i]; br[0] = L; k = 1
            continue
        add = 0; flip = False
        if d >= 0 and x[i] >= L + b: add = int((x[i] - L) / b)
        elif d <= 0 and x[i] <= L - b: add = -int((L - x[i]) / b)
        elif d > 0 and x[i] <= L - 2 * b: add = -int((L - x[i]) / b); flip = True
        elif d < 0 and x[i] >= L + 2 * b: add = int((x[i] - L) / b); flip = True
        if add == 0:
            continue
        nd = 1 if add > 0 else -1
        if flip: run = 0
        cnt = min(abs(add), 400); first = 1 if flip else 0      # the turn itself uses up one brick
        hi = -np.inf; lo = np.inf; lo10 = np.inf
        for q in range(max(0, k - 20), k): hi = max(hi, br[q]); lo = min(lo, br[q])
        for q in range(max(0, k - 10), k): lo10 = min(lo10, br[q])
        step = (abs(add) / cnt) * b
        for q in range(cnt):
            L += nd * step
            if q >= first and k < len(br):
                br[k] = L; k += 1
        r0 = run; run += cnt - first; d = nd
        if k >= 22:
            if L < lo - 1e-12: tr = -1.0
            if L > hi + 1e-12:
                if tr <= 0 or r0 == 0:
                    S[2, i] = 1; ST[2, i] = lo10 - 0.05 * b; TG[2, i] = np.nan
                tr_new = 1.0
            else: tr_new = tr
            if flip and nd > 0:
                S[0, i] = 1; ST[0, i] = L - 3 * b; TG[0, i] = np.nan
                if tr > 0 and lo10 > lo:
                    S[3, i] = 1; ST[3, i] = lo10 - b; TG[3, i] = np.nan
            if nd > 0 and r0 < 3 <= run:
                S[1, i] = 1; ST[1, i] = L - 3 * b; TG[1, i] = np.nan
            tr = tr_new
        if flip: b = box[i]
        dirn[i] = d; trend[i] = tr


@njit
def range_bars(o, h, l, c, a, kr, S, ST, TG):
    """Range bars of kr x ATR built from each candle's path (open, the extreme behind the close, the other
    extreme, close). Signal: a higher swing low, then a close above the last swing high, on range bars."""
    n = len(c); N = 6 * n + 64
    rh = np.zeros(N); rl = np.zeros(N); m = 0; k = 0; zb, zp, zh = zz_new(N)
    hi = lo = np.nan; R = np.nan; used = -1; path = np.zeros(4)
    for i in range(n):
        x = a[i]
        if x != x:
            continue
        if R != R:
            R = kr * x; hi = lo = c[i]
            continue
        path[0] = o[i]; path[3] = c[i]
        if c[i] >= o[i]: path[1] = l[i]; path[2] = h[i]
        else: path[1] = h[i]; path[2] = l[i]
        for q in range(4):
            v = path[q]
            for _ in range(60):
                if v > hi:
                    if v - lo >= R:
                        cl = lo + R
                        if k < N: rh[k] = cl; rl[k] = lo; k += 1; m, ch = zz(rh, rl, k - 1, 2, zb, zp, zh, m)
                        hi = lo = cl; R = kr * x
                        continue
                    hi = v
                elif v < lo:
                    if hi - v >= R:
                        cl = hi - R
                        if k < N: rh[k] = hi; rl[k] = cl; k += 1; m, ch = zz(rh, rl, k - 1, 2, zb, zp, zh, m)
                        hi = lo = cl; R = kr * x
                        continue
                    lo = v
                break
        hb, hp, _b, _p, _q, _r = last_swings(zb, zp, zh, m, True)
        lb, lp, lb2, lp2, _q, _r = last_swings(zb, zp, zh, m, False)
        if hb >= 0 and lb2 >= 0 and hb != used and c[i] > hp:
            used = hb
            if lp > lp2:
                S[4, i] = 1; ST[4, i] = lp - 0.1 * x; TG[4, i] = c[i] + (hp - lp)


# ================================================================== 12. Order flow and footprint
FLOW = ('absorption', 'cvd divergence', 'breakout with buyers', 'low without sellers', 'exhaustion',
        'flow trend', 'big trades', 'trapped sellers')


@njit
def flow(o, h, l, c, a, dr, z, tz, cvd, fe, foot, hh, ll, s, zt, S, ST, TG):
    """dr: (taker buys - taker sells) / volume per bar; z: its 50-bar z-score; tz: z-score of the average trade
    size; cvd: running sum of taker buys less sells; fe: an average of dr; foot: +1 when the heaviest
    net selling of the bar's own hours is trapped below its close; hh, ll: extremes of the 20 bars before."""
    n = len(c); zb, zp, zh = zz_new(n); m = 0; seen = -1
    for i in range(6, n):
        m, ch = zz(h, l, i, s, zb, zp, zh, m); x = a[i]
        if x != x or z[i] != z[i] or ll[i] != ll[i]:
            continue
        rg = h[i] - l[i]; cp = (c[i] - l[i]) / rg if rg > 0 else 0.5
        if z[i] <= -zt and cp >= 0.5 and l[i] <= ll[i] + 0.5 * x:
            S[0, i] = 1; ST[0, i] = l[i] - 0.1 * x; TG[0, i] = np.nan
        if ch and m >= 3 and not zh[m - 1] and zb[m - 1] != seen:
            lb, lp, lb2, lp2, _q, _r = last_swings(zb, zp, zh, m, False)
            seen = lb
            if lb2 >= 0 and lp < lp2 and cvd[lb] > cvd[lb2]:
                hp = zp[m - 2]
                S[1, i] = 1; ST[1, i] = lp - 0.1 * x; TG[1, i] = hp if hp > c[i] else np.nan
        if c[i] > hh[i] and c[i - 1] <= hh[i - 1] and z[i] >= zt / 2:
            S[2, i] = 1; ST[2, i] = c[i] - 2.0 * x; TG[2, i] = np.nan
        if c[i] < ll[i] and z[i] >= 0.5:
            S[3, i] = 1; ST[3, i] = l[i] - 0.5 * x; TG[3, i] = np.nan
        if z[i - 1] <= -zt and c[i - 1] < c[i - 6] - 2.0 * x and c[i] > o[i] and z[i] > -0.5:
            S[4, i] = 1; ST[4, i] = min(l[i], l[i - 1]) - 0.1 * x; TG[4, i] = np.nan
        if fe[i] > 0 and fe[i - 1] <= 0:
            S[5, i] = 1; ST[5, i] = c[i] - 2.5 * x; TG[5, i] = np.nan
        if tz[i] >= zt and dr[i] > 0 and c[i] > o[i]:
            S[6, i] = 1; ST[6, i] = l[i] - 0.1 * x; TG[6, i] = np.nan
        if foot[i] > 0:
            S[7, i] = 1; ST[7, i] = l[i] - 0.1 * x; TG[7, i] = np.nan


@njit
def footprint(h1, l1, d1, v1, tf, n, h, l, c):
    """Trapped traders from the bar's own hours: +1 when the hour with the heaviest net selling (at least
    3% of the bar's volume) sits in the bar's lower third and the bar closes above it, -1 mirrored."""
    o = np.zeros(n)
    if tf == 1:
        return o
    for i in range(n):
        rg = h[i] - l[i]; tot = 0.0; lo = hi = -1; dl = dh = 0.0
        for q in range(i * tf, (i + 1) * tf):
            tot += v1[q]
            if d1[q] < dl: dl = d1[q]; lo = q
            if d1[q] > dh: dh = d1[q]; hi = q
        if rg <= 0 or tot <= 0:
            continue
        up = lo >= 0 and -dl >= 0.03 * tot and (h1[lo] + l1[lo]) / 2 <= l[i] + rg / 3 and c[i] > h1[lo]
        dn = hi >= 0 and dh >= 0.03 * tot and (h1[hi] + l1[hi]) / 2 >= h[i] - rg / 3 and c[i] < l1[hi]
        if up and not dn: o[i] = 1.0
        elif dn and not up: o[i] = -1.0
    return o
