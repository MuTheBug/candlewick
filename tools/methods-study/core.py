# Compiled building blocks: averages, swings, session volume profiles, and the trade simulator.
#
# Fills copy src/backtest/engine.cpp: a signal at a bar's close is filled at the next open with
# 0.02% slippage, a stop fills with 0.02% + 2% of ATR(14) slippage (at the open when the bar
# gaps past it), a target fills at its price, a stop counts before a target in the same bar,
# each side pays 0.055%, and funding is charged on the position's value at every settlement.
import math
import numpy as np
import numba as nb

SLIP, FEE = 0.0002, 0.00055
njit = nb.njit(cache=True)
NaN = np.nan


# ------------------------------------------------------------------ averages and extremes
@njit
def atr(h, l, c, n):                 # Wilder's ATR, seeded like the app's
    o = np.full(len(c), np.nan); s = 0.0; a = np.nan
    for i in range(len(c)):
        t = h[i] - l[i]
        if i > 0:
            t = max(t, abs(h[i] - c[i - 1]), abs(l[i] - c[i - 1]))
        if i < n:
            s += t
            if i + 1 == n:
                a = s / n
        else:
            a = (a * (n - 1) + t) / n
        o[i] = a
    return o


@njit
def ema(x, n):                       # seeded with the average of the first n valid values, like the app's
    o = np.full(len(x), np.nan); f = 0
    while f < len(x) and x[f] != x[f]:
        f += 1
    if f + n > len(x):
        return o
    s = 0.0
    for i in range(f, f + n):
        s += x[i]
    p = s / n; o[f + n - 1] = p; k = 2.0 / (n + 1)
    for i in range(f + n, len(x)):
        if x[i] == x[i]:
            p = k * x[i] + (1 - k) * p
        o[i] = p
    return o


@njit
def sma(x, n):
    o = np.full(len(x), np.nan); s = 0.0
    for i in range(len(x)):
        s += x[i]
        if i >= n:
            s -= x[i - n]
        if i + 1 >= n:
            o[i] = s / n
    return o


@njit
def meanstd(x, n):                   # mean and standard deviation of the last n values
    m = np.full(len(x), np.nan); d = np.full(len(x), np.nan)
    for i in range(n - 1, len(x)):
        s = 0.0
        for k in range(i - n + 1, i + 1):
            s += x[k]
        s /= n; q = 0.0
        for k in range(i - n + 1, i + 1):
            q += (x[k] - s) ** 2
        m[i] = s; d[i] = math.sqrt(q / n)
    return m, d


@njit
def rmax(x, n):                      # highest of the last n values, this one included
    o = np.full(len(x), np.nan); q = np.empty(len(x), np.int64); a = b = 0
    for i in range(len(x)):
        while b > a and x[q[b - 1]] <= x[i]:
            b -= 1
        q[b] = i; b += 1
        while q[a] <= i - n:
            a += 1
        if i + 1 >= n:
            o[i] = x[q[a]]
    return o


@njit
def rmin(x, n):
    return -rmax(-x, n)


@njit
def prev(x):                         # the value one bar earlier
    o = np.empty_like(x); o[0] = np.nan; o[1:] = x[:-1]
    return o


# ------------------------------------------------------------------ swings (levels::ZigZag in the app)
@njit
def zz(h, l, i, L, zb, zp, zh, m):
    """Swings confirmed at the close of bar i (L bars each side), alternating high and low; a more
    extreme swing replaces the last one of its kind. Returns the new count and if it changed."""
    if i < 2 * L:
        return m, False
    j = i - L; hi = lo = True
    for q in range(j - L, j):
        if h[q] >= h[j]: hi = False
        if l[q] <= l[j]: lo = False
    for q in range(j + 1, i + 1):
        if h[q] > h[j]: hi = False
        if l[q] < l[j]: lo = False
    if not (hi or lo):
        return m, False
    ch = False; low_first = m > 0 and zh[m - 1]
    for p in range(2):
        want = (p == 0) != low_first
        if (want and not hi) or ((not want) and not lo):
            continue
        x = h[j] if want else l[j]
        if m > 0 and zh[m - 1] == want:
            if (x > zp[m - 1]) if want else (x < zp[m - 1]):
                zb[m - 1] = j; zp[m - 1] = x; ch = True
        else:
            zb[m] = j; zp[m] = x; zh[m] = want; m += 1; ch = True
    return m, ch


@njit
def zz_new(n):
    return np.zeros(n + 2, np.int64), np.zeros(n + 2), np.zeros(n + 2, np.bool_)


# ------------------------------------------------------------------ volume profile per session
@njit
def profile_sessions(h, l, v, ses, ns, nb_, share):
    """For each session: point of control, value area high and low (`share` of the volume), high,
    low. Each hour's volume is spread evenly over its range."""
    out = np.full((ns, 5), np.nan); a = 0; n = len(h)
    b = np.zeros(nb_)
    while a < n:
        z = a; hi = -np.inf; lo = np.inf; tot = 0.0
        while z < n and ses[z] == ses[a]:
            hi = max(hi, h[z]); lo = min(lo, l[z]); tot += v[z]; z += 1
        k = ses[a]
        out[k, 3] = hi; out[k, 4] = lo
        if hi > lo and tot > 0:
            w = (hi - lo) / nb_; b[:] = 0.0
            for q in range(a, z):
                if v[q] <= 0:
                    continue
                x = (l[q] - lo) / w; y = (h[q] - lo) / w
                i0 = min(nb_ - 1, int(x)); i1 = min(nb_ - 1, int(y))
                if i0 == i1 or y - x <= 0:
                    b[i0] += v[q]
                else:
                    for t in range(i0, i1 + 1):
                        s = min(y, t + 1.0) - max(x, float(t))
                        if s > 0:
                            b[t] += v[q] * s / (y - x)
            pc = 0
            for t in range(1, nb_):
                if b[t] > b[pc]: pc = t
            up = dn = pc; acc = b[pc]
            while acc < share * tot and (dn > 0 or up < nb_ - 1):
                bu = b[up + 1] if up < nb_ - 1 else -1.0
                bd = b[dn - 1] if dn > 0 else -1.0
                if bu >= bd:
                    up += 1; acc += bu
                else:
                    dn -= 1; acc += bd
            out[k, 0] = lo + (pc + 0.5) * w; out[k, 1] = lo + (up + 1) * w; out[k, 2] = lo + dn * w
        a = z
    return out


# ------------------------------------------------------------------ the simulator
@njit
def walk(o, h, l, c, at, FA, FM, i, d, px, stop, tp, slope, trail, xs, usex, maxb):
    """One trade signalled at the close of bar i and filled at px on the next open.
    Returns (exit bar, R after costs and funding, 1 if a signal closed it at that bar's open)."""
    n = len(c); e = i + 1; risk = d * (px - stop); st = stop; pend = False
    f0 = FA[e]; xp = c[n - 1]; fx = FM[n - 1]; xb = n - 1; op = 0
    for j in range(e, n):
        if pend:
            xp = o[j] * (1 - d * SLIP); fx = FA[j]; xb = j; op = 1
            break
        t = tp + slope * (j - i)
        ss = SLIP + 0.02 * at[j - 1] / o[j]
        if j > e:
            if d * (o[j] - st) <= 0:
                xp = o[j] * (1 - d * ss); fx = FA[j]; xb = j
                break
            if d * (o[j] - t) >= 0:
                xp = o[j]; fx = FA[j]; xb = j
                break
        if d * ((l[j] if d > 0 else h[j]) - st) <= 0:
            xp = st * (1 - d * ss); fx = FM[j]; xb = j
            break
        if d * ((h[j] if d > 0 else l[j]) - t) >= 0:
            xp = t; fx = FM[j]; xb = j
            break
        if trail > 0:
            ns = c[j] - d * trail * at[j]
            if d * (ns - st) > 0: st = ns
        if usex and d * xs[j] < 0: pend = True
        if maxb > 0 and j - i >= maxb: pend = True
    return xb, (d * (xp - px) - FEE * (px + xp) - d * (fx - f0)) / risk, op


@njit
def simulate(o, h, l, c, at, FA, FM, liq, top, side200, month, idx, dr, stp, tgt, slp, mb, mode, xs,
             min_atr, span, seed, cells, log):
    """Trades one signal list, one position at a time.
    mode 0: the setup's own target (3R when it has none); 1: 2R; 2: a 3 ATR trailing stop, no
    target; 3: out when the method's state turns against the trade. The setup's stop is always
    on, at least min_atr x ATR away. Every trade has a control: the same trade at a random bar
    up to `span` bars later. cells: [month, side, EMA200 side, top-20, real|control, field],
    field = trades, R capped to [-3, 10], its square, wins, uncapped R, bars held.
    log: optional rows (signal bar, side, R, control R, exit bar) for the first len(log) trades."""
    n = len(c); free = -1; np.random.seed(seed); nl = 0
    for q in range(len(idx)):
        i = idx[q]
        if i < free or i + 1 >= n or not liq[i] or at[i] != at[i]:
            continue
        d = dr[q]; px = o[i + 1] * (1 + d * SLIP); st = stp[q]
        if d * (c[i] - st) < min_atr * at[i] or st != st:
            st = c[i] - d * min_atr * at[i]
        risk = d * (px - st)
        if not risk > 0.0003 * px or (d > 0 and st <= 0):
            continue
        tp = np.nan; sl = 0.0
        if mode == 0:
            tp = tgt[q]; sl = slp[q]
            if tp != tp: tp = px + d * 3.0 * risk; sl = 0.0
        elif mode == 1:
            tp = px + d * 2.0 * risk
        if tp == tp and (d * (tp - px) <= 0 or tp <= 0):
            continue
        tr = 3.0 if mode == 2 else 0.0
        j, R, op = walk(o, h, l, c, at, FA, FM, i, d, px, st, tp, sl, tr, xs, mode == 3, mb[q])
        free = j - 1 if op else j
        sd = 0 if d > 0 else 1; s2 = side200[i]; w = 0 if s2 == 0 else (1 if s2 == d else 2)
        tt = 1 if top[i] else 0; mo = month[i]
        r = min(10.0, max(-3.0, R))
        z = cells[mo, sd, w, tt, 0]
        z[0] += 1; z[1] += r; z[2] += r * r; z[3] += R > 0; z[4] += R; z[5] += j - i
        k = i + 1 + int(np.random.random() * span); R2 = np.nan
        if k + 1 < n:
            p2 = o[k + 1] * (1 + d * SLIP); s_ = p2 * (1 - d * risk / px)
            t2 = p2 * (1 + (tp - px) / px)
            j2, R2, _ = walk(o, h, l, c, at, FA, FM, k, d, p2, s_, t2, sl * p2 / px, tr, xs, mode == 3, mb[q])
            r = min(10.0, max(-3.0, R2)); z = cells[mo, sd, w, tt, 1]
            z[0] += 1; z[1] += r; z[2] += r * r; z[3] += R2 > 0; z[4] += R2; z[5] += j2 - k
        if nl < len(log):
            log[nl, 0] = i; log[nl, 1] = d; log[nl, 2] = R; log[nl, 3] = R2; log[nl, 4] = j; nl += 1
    return nl


@njit
def outcomes(o, h, l, c, at, FA, FM, ok, idx, dr, stp, tgt, slp, mb, xs, min_atr, span, seed, out, ex):
    """Every signal on its own (no waiting for the last trade to close), traded with each of the four
    exits of simulate(), next to its control. out: [signal, exit, (R, control R)], NaN = no trade.
    ex: [signal, (exit bar of the four exits, entry price, distance to the stop)]."""
    n = len(c); np.random.seed(seed)
    for q in range(len(idx)):
        i = idx[q]; out[q] = np.nan
        if i + 1 >= n or not ok[i] or at[i] != at[i]:
            continue
        d = dr[q]; px = o[i + 1] * (1 + d * SLIP); st = stp[q]
        if d * (c[i] - st) < min_atr * at[i] or st != st:
            st = c[i] - d * min_atr * at[i]
        risk = d * (px - st)
        if not risk > 0.0003 * px or (d > 0 and st <= 0):
            continue
        k = i + 1 + int(np.random.random() * span); ex[q, 4] = px; ex[q, 5] = risk
        for m in range(4):
            tp = np.nan; sl = 0.0
            if m == 0:
                tp = tgt[q]; sl = slp[q]
                if tp != tp: tp = px + d * 3.0 * risk; sl = 0.0
            elif m == 1:
                tp = px + d * 2.0 * risk
            if tp == tp and (d * (tp - px) <= 0 or tp <= 0):
                continue
            tr = 3.0 if m == 2 else 0.0
            j, R, op = walk(o, h, l, c, at, FA, FM, i, d, px, st, tp, sl, tr, xs, m == 3, mb[q])
            out[q, m, 0] = min(10.0, max(-3.0, R)); ex[q, m] = j - 1 if op else j
            if k + 1 < n:
                p2 = o[k + 1] * (1 + d * SLIP)
                _, R, _ = walk(o, h, l, c, at, FA, FM, k, d, p2, p2 * (1 - d * risk / px), p2 * (1 + (tp - px) / px),
                               sl * p2 / px, tr, xs, m == 3, mb[q])
                out[q, m, 1] = min(10.0, max(-3.0, R))


@njit
def breakout(c, hh, ll):
    """+1 on the first close above the highest high before it, -1 below the lowest low."""
    o = np.zeros(len(c), np.int8)
    for i in range(1, len(c)):
        if c[i] > hh[i] and c[i - 1] <= hh[i - 1]: o[i] = 1
        elif c[i] < ll[i] and c[i - 1] >= ll[i - 1]: o[i] = -1
    return o


@njit
def daily_pnl(o, h, l, c, at, FA, FM, ok, day, idx, dr, stp, tgt, slp, mb, mode, xs, min_atr, out, gross):
    """Trades one signal list like simulate() and spreads each trade's profit (in units of the money
    risked, after costs and funding) over the days it was open, marked at each close. gross: the
    position's value per unit of risk, by day."""
    n = len(c); free = -1; nt = 0
    for q in range(len(idx)):
        i = idx[q]
        if i < free or i + 1 >= n or not ok[q] or at[i] != at[i]:
            continue
        d = dr[q]; px = o[i + 1] * (1 + d * SLIP); st = stp[q]
        if d * (c[i] - st) < min_atr * at[i] or st != st:
            st = c[i] - d * min_atr * at[i]
        risk = d * (px - st)
        if not risk > 0.0003 * px or (d > 0 and st <= 0):
            continue
        tp = np.nan; sl = 0.0
        if mode == 0:
            tp = tgt[q]; sl = slp[q]
            if tp != tp: tp = px + d * 3.0 * risk; sl = 0.0
        elif mode == 1:
            tp = px + d * 2.0 * risk
        if tp == tp and (d * (tp - px) <= 0 or tp <= 0):
            continue
        j, R, op = walk(o, h, l, c, at, FA, FM, i, d, px, st, tp, sl, 3.0 if mode == 2 else 0.0, xs, mode == 3, mb[q])
        free = j - 1 if op else j
        nt += 1; seen = 0.0; last = -1
        for k in range(i + 1, j):                            # open at the close of bar k
            m = (d * (c[k] - px) - FEE * px - d * (FM[k] - FA[i + 1])) / risk
            out[day[k]] += m - seen; seen = m
            if day[k] != last:
                gross[day[k]] += px / risk; last = day[k]
        out[day[j]] += R - seen
    return nt
