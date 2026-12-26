# Detectors, part 1: SMC/ICT, auction market theory (market profile), Dow, harmonics, Gann, VSA.
#
# Every detector is written for longs and run a second time on mirrored prices (negated, high and
# low swapped) for shorts. It fills row k of S (1 = signal at this bar's close), ST (stop), TG
# (target, NaN when the setup has none), SL (the target's slope per bar) and MB (bars it may stay
# open, 0 = no limit). A swing is known `s` bars after it, so nothing here looks ahead.
import math
import numpy as np
from core import njit, zz, zz_new


@njit
def last_swings(zb, zp, zh, m, want):
    """Bars and prices of the last three swings of one kind: b1, p1 (newest), b2, p2, b3, p3."""
    b1 = b2 = b3 = -1; p1 = p2 = p3 = np.nan
    for q in range(m - 1, max(-1, m - 8), -1):
        if zh[q] == want:
            if b1 < 0: b1 = zb[q]; p1 = zp[q]
            elif b2 < 0: b2 = zb[q]; p2 = zp[q]
            else:
                b3 = zb[q]; p3 = zp[q]
                break
    return b1, p1, b2, p2, b3, p3


# ================================================================== 1. Smart money concepts / ICT
SMC = ('bos', 'choch', 'order block', 'fair value gap', 'sweep', 'equal lows sweep', 'prior low sweep',
       'ict 2022', 'ote', 'asia sweep')


@njit
def smc(o, h, l, c, a, s, pdh, pdl, pkey, hod, tf, S, ST, TG, MB, state):
    n = len(c); zb, zp, zh = zz_new(n); m = 0; s2 = max(2, s // 2)
    yb, yp, yh = zz_new(n); k = 0
    NB = 12
    ob = np.zeros((NB, 4)); nob = 0          # top, bottom, born, highest since
    fg = np.zeros((NB, 5)); nfg = 0          # top, bottom, born, highest since, stop
    brH = brL = swp = eq = ote = -1; tr = 0; pd_done = -1
    stage = 0; sw_bar = 0; sw_low = 0.0; ft = fb = 0.0; ms = 0
    alo = np.inf; ahi = -np.inf; adone = True
    for i in range(n):
        m, _ = zz(h, l, i, s, zb, zp, zh, m)
        k, _ = zz(h, l, i, s2, yb, yp, yh, k)
        x = a[i]
        if x != x or i < 3:
            continue
        hb, hp, _b, _p, _q, _r = last_swings(zb, zp, zh, m, True)
        lb, lp, lb2, lp2, _q, _r = last_swings(zb, zp, zh, m, False)
        # ---- structure breaks on the close
        if lb >= 0 and lb != brL and c[i] < lp:
            tr = -1; brL = lb
        if hb >= 0 and hb != brH and c[i] > hp:
            kd = 0 if tr > 0 else 1
            brH = hb; tr = 1; lo = np.inf; lob = i
            for q in range(hb, i + 1):
                if l[q] <= lo: lo = l[q]; lob = q
            S[kd, i] = 1; ST[kd, i] = lo - 0.1 * x; TG[kd, i] = c[i] + (hp - lo)
            q = lob
            while q > max(0, lob - 10) and c[q] >= o[q]: q -= 1
            if c[q] >= o[q]: q = lob
            if nob == NB:
                ob[:-1] = ob[1:].copy(); nob -= 1
            ob[nob, 0] = h[q]; ob[nob, 1] = min(l[q], lo); ob[nob, 2] = i; ob[nob, 3] = h[i]; nob += 1
        state[i] = tr
        # ---- order block: first return to the last down candle before the break
        w = 0
        for q in range(nob):
            top, bot, born, mx = ob[q, 0], ob[q, 1], ob[q, 2], ob[q, 3]
            keep = True
            if i > born:
                if l[i] <= top:
                    keep = False
                    if c[i] > bot and tr > 0 and S[2, i] == 0:
                        S[2, i] = 1; ST[2, i] = bot - 0.1 * x; TG[2, i] = mx if mx > c[i] else np.nan
                elif i - born > 100: keep = False
            if keep:
                ob[w] = ob[q]; ob[w, 3] = max(mx, h[i]); w += 1
        nob = w
        # ---- fair value gap: first return into a three-candle gap, with the structure
        w = 0
        for q in range(nfg):
            top, bot, born, mx, sp = fg[q, 0], fg[q, 1], fg[q, 2], fg[q, 3], fg[q, 4]
            keep = True
            if l[i] <= top:
                keep = False
                if c[i] >= bot and tr > 0 and S[3, i] == 0:
                    S[3, i] = 1; ST[3, i] = sp - 0.1 * x; TG[3, i] = mx if mx > c[i] else np.nan
            elif i - born > 100: keep = False
            if keep:
                fg[w] = fg[q]; fg[w, 3] = max(mx, h[i]); w += 1
        nfg = w
        if l[i] - h[i - 2] >= 0.25 * x and c[i - 1] - o[i - 1] >= 0.75 * x:
            if nfg == NB:
                fg[:-1] = fg[1:].copy(); nfg -= 1
            fg[nfg, 0] = l[i]; fg[nfg, 1] = h[i - 2]; fg[nfg, 2] = i; fg[nfg, 3] = h[i]
            fg[nfg, 4] = min(l[i - 2], l[i - 1]); nfg += 1
        # ---- liquidity sweeps: a wick through old lows that closes back above them
        swept = False
        opp = hp if hb >= 0 and hp > c[i] else np.nan
        if lb >= 0 and lb != swp and lb != brL and l[i] < lp:
            swp = lb
            if c[i] > lp:
                swept = True
                S[4, i] = 1; ST[4, i] = l[i] - 0.1 * x; TG[4, i] = opp
                if lb2 >= 0 and abs(lp - lp2) <= 0.2 * x and lb != eq:
                    eq = lb; S[5, i] = 1; ST[5, i] = l[i] - 0.1 * x; TG[5, i] = opp
        if pdl[i] == pdl[i] and pd_done != pkey[i] and l[i] < pdl[i]:
            pd_done = pkey[i]
            if c[i] > pdl[i]:
                swept = True
                S[6, i] = 1; ST[6, i] = l[i] - 0.1 * x; TG[6, i] = pdh[i] if pdh[i] > c[i] else np.nan
        # ---- ICT 2022 model: sweep, structure shift that leaves a gap, entry on the return to the gap
        if stage == 1:
            sw_low = min(sw_low, l[i])
            yhb, yhp, _b, _p, _q, _r = last_swings(yb, yp, yh, k, True)
            if i - sw_bar > 20:
                stage = 0
            elif yhb >= 0 and c[i] > yhp:
                stage = 0
                for q in range(i, sw_bar + 1, -1):
                    if l[q] - h[q - 2] >= 0.1 * x:
                        ft = l[q]; fb = h[q - 2]; ms = i; stage = 2
                        break
        elif stage == 2:
            if i - ms > 20 or c[i] < sw_low:
                stage = 0
            elif l[i] <= ft:
                stage = 0
                if c[i] >= fb:
                    S[7, i] = 1; ST[7, i] = sw_low - 0.1 * x; TG[7, i] = opp
        if swept and stage != 2:
            stage = 1; sw_bar = i; sw_low = l[i]
        # ---- optimal trade entry: 62-79% back into the last up leg
        if tr > 0 and hb > lb >= 0 and hb != ote and hp - lp >= 2 * x and l[i] <= hp - 0.62 * (hp - lp):
            ote = hb
            if c[i] >= hp - 0.79 * (hp - lp):
                S[8, i] = 1; ST[8, i] = lp - 0.1 * x; TG[8, i] = hp
        # ---- Asia range (00-08 UTC) swept in the London or New York session, 1h bars only
        if tf == 1:
            u = hod[i]
            if u == 0: alo = np.inf; ahi = -np.inf; adone = False
            if u < 8: alo = min(alo, l[i]); ahi = max(ahi, h[i])
            elif u < 20 and not adone and l[i] < alo:
                if c[i] > alo:
                    S[9, i] = 1; ST[9, i] = l[i] - 0.1 * x; TG[9, i] = ahi if ahi > c[i] else np.nan
                    MB[9, i] = 23 - u
                adone = True


# ================================================================== 2. Auction market theory
AMT = ('80% rule', 'failed auction', 'acceptance', 'value migration', 'naked poc', 'balance breakout')


@njit
def amt(o, h, l, c, a, ses, POC, VAH, VAL, HI, LO, S, ST, TG):
    """Against the prior sessions' volume profiles (POC, value area)."""
    n = len(c); NK = 24; nk = np.zeros((NK, 2)); nn = 0
    slo = 0.0; op = 0.0; ins = acc = 0; d80 = dfa = dac = dvm = dbb = False
    for i in range(n):
        g = ses[i]
        if i == 0 or ses[i - 1] != g:
            slo = np.inf; op = o[i]; ins = acc = 0; d80 = dfa = dac = dvm = dbb = False
            if g >= 1 and POC[g - 1] == POC[g - 1]:
                if nn == NK:
                    nk[:-1] = nk[1:].copy(); nn -= 1
                nk[nn, 0] = POC[g - 1]; nk[nn, 1] = g - 1; nn += 1
        slo = min(slo, l[i]); x = a[i]
        # naked POC: the first touch of an untested old point of control, from above
        w = 0
        for q in range(nn):
            v = nk[q, 0]
            if l[i] <= v <= h[i]:
                if i > 0 and x == x and c[i - 1] > v and c[i] > v and g - nk[q, 1] >= 2 and S[4, i] == 0:
                    S[4, i] = 1; ST[4, i] = v - 1.0 * x; TG[4, i] = np.nan
            else:
                nk[w] = nk[q]; w += 1
        nn = w
        if g < 3 or x != x or VAH[g - 1] != VAH[g - 1] or VAH[g - 2] != VAH[g - 2] or VAH[g - 3] != VAH[g - 3]:
            continue
        vh, vl, pc = VAH[g - 1], VAL[g - 1], POC[g - 1]
        # 80% rule: opened below value, two closes back inside, aim for the other edge
        ins = ins + 1 if vl < c[i] < vh else 0
        if op < vl and not d80 and ins == 2:
            d80 = True; S[0, i] = 1; ST[0, i] = slo - 0.1 * x; TG[0, i] = vh
        # failed auction: a look below value that closes back inside
        if op > vl and not dfa and l[i] < vl:
            dfa = True
            if c[i] > vl:
                S[1, i] = 1; ST[1, i] = l[i] - 0.1 * x; TG[1, i] = pc if pc > c[i] else vh
        # acceptance: opened inside or below value, two closes above it
        acc = acc + 1 if c[i] > vh else 0
        if op < vh and not dac and acc == 2:
            dac = True; S[2, i] = 1; ST[2, i] = pc; TG[2, i] = c[i] + (vh - vl)
        # value migrating up: buy the dip to the last point of control
        if (vl > VAL[g - 2] and vh > VAH[g - 2] and op > pc and not dvm and l[i] <= pc):
            dvm = True
            if c[i] > pc:
                S[3, i] = 1; ST[3, i] = vl - 0.1 * x; TG[3, i] = HI[g - 1] if HI[g - 1] > c[i] else np.nan
        # balance: three overlapping value areas, then a close out of the top
        bl = max(vl, VAL[g - 2], VAL[g - 3]); bh = min(vh, VAH[g - 2], VAH[g - 3])
        if bl < bh and not dbb:
            top = max(vh, VAH[g - 2], VAH[g - 3]); bot = min(vl, VAL[g - 2], VAL[g - 3])
            if c[i] > top:
                dbb = True; S[5, i] = 1; ST[5, i] = (top + bot) / 2; TG[5, i] = c[i] + (top - bot)


# ================================================================== 3. Dow theory
DOW = ('break', 'break + volume', 'break + BTC and ETH', 'higher low', 'line breakout')


@njit
def dow(o, h, l, c, v, a, s, vavg, hh, ll, mk, S, ST, TG, state):
    """hh, ll: highest high and lowest low of the 20 bars before; mk: +1 when BTC and ETH both trend
    up by the same rule, -1 when both trend down."""
    n = len(c); zb, zp, zh = zz_new(n); m = 0; brH = brL = seen = -1; tr = 0
    for i in range(n):
        m, _ = zz(h, l, i, s, zb, zp, zh, m)
        x = a[i]
        if x != x:
            continue
        hb, hp, hb2, hp2, _q, _r = last_swings(zb, zp, zh, m, True)
        lb, lp, lb2, lp2, _q, _r = last_swings(zb, zp, zh, m, False)
        if hb2 >= 0 and lb2 >= 0:
            if lb != brL and c[i] < lp:
                brL = lb
                if hp < hp2: tr = -1
                elif tr > 0: tr = 0
            if hb != brH and c[i] > hp:
                brH = hb
                if lp > lp2:
                    tr = 1; tg = c[i] + (hp - lp)
                    S[0, i] = 1; ST[0, i] = lp - 0.1 * x; TG[0, i] = tg
                    if vavg[i] == vavg[i] and v[i] > 1.5 * vavg[i]:
                        S[1, i] = 1; ST[1, i] = lp - 0.1 * x; TG[1, i] = tg
                    if mk[i] > 0:
                        S[2, i] = 1; ST[2, i] = lp - 0.1 * x; TG[2, i] = tg
                elif tr < 0: tr = 0
            if tr > 0 and lb > hb and lb != seen and lp > lp2:
                seen = lb
                if c[i] < hp:
                    S[3, i] = 1; ST[3, i] = lp - 0.1 * x; TG[3, i] = hp
        # a "line": 20 bars inside 4 ATR, then a close above it
        if i > 0 and hh[i] == hh[i] and hh[i] - ll[i] <= 4 * a[i - 1] and c[i] > hh[i]:
            S[4, i] = 1; ST[4, i] = (hh[i] + ll[i]) / 2; TG[4, i] = c[i] + 2 * (hh[i] - ll[i])
        state[i] = tr


# ================================================================== 4. Harmonic patterns
HARM = ('gartley', 'bat', 'butterfly', 'crab', 'any, D confirmed')
#            AB/XA lo hi     CD/BC lo hi   AD/XA
_G = np.array([[0.618, 0.618, 1.130, 1.618, 0.786],
               [0.382, 0.500, 1.618, 2.618, 0.886],
               [0.786, 0.786, 1.618, 2.618, 1.272],
               [0.382, 0.618, 2.240, 3.618, 1.618]])


@njit
def harm(o, h, l, c, a, s, tol, G, S, ST, TG):
    n = len(c); zb, zp, zh = zz_new(n); m = 0
    wait = np.zeros((4, 7)); on = np.zeros(4, np.bool_)     # D, limit, X, A, C, C's bar, expiry
    done = -1
    for i in range(n):
        m, ch = zz(h, l, i, s, zb, zp, zh, m); x = a[i]
        if x != x:
            continue
        if ch and m >= 4 and zh[m - 1]:
            X, A, B, C = zp[m - 4], zp[m - 3], zp[m - 2], zp[m - 1]
            xa, ab, bc = A - X, A - B, C - B
            on[:] = False
            if xa >= 2 * x and ab > 0 and B > X and 0 < bc and C < A:
                r1, r2 = ab / xa, bc / ab
                for k in range(4):
                    if G[k, 0] - tol <= r1 <= G[k, 1] + tol and 0.382 - tol <= r2 <= 0.886 + tol:
                        D = A - G[k, 4] * xa; r3 = (C - D) / bc
                        if G[k, 2] * (1 - tol) <= r3 <= G[k, 3] * (1 + tol):
                            on[k] = True; w = wait[k]
                            w[0] = D; w[1] = D - 2 * tol * xa; w[2] = X; w[3] = A; w[4] = C
                            w[5] = zb[m - 1]; w[6] = i + (zb[m - 1] - zb[m - 4])
        for k in range(4):
            if not on[k]:
                continue
            w = wait[k]
            if i > w[6] or c[i] > w[4]:
                on[k] = False
            elif l[i] <= w[0]:
                on[k] = False
                if c[i] > w[1]:
                    S[k, i] = 1
                    ST[k, i] = (min(w[2], l[i]) - 0.1 * x) if G[k, 4] < 1 else (min(l[i], w[1]) - 0.1 * x)
                    TG[k, i] = w[0] + 0.618 * (w[3] - w[0])
        # the same patterns once D is a confirmed swing low
        if ch and m >= 5 and not zh[m - 1] and zb[m - 1] != done:
            X, A, B, C, D = zp[m - 5], zp[m - 4], zp[m - 3], zp[m - 2], zp[m - 1]
            xa, ab, bc, cd = A - X, A - B, C - B, C - D
            if xa >= 2 * x and ab > 0 and B > X and 0 < bc and C < A and cd > 0:
                r1, r2, r3, r4 = ab / xa, bc / ab, cd / bc, (A - D) / xa
                for k in range(4):
                    if (G[k, 0] - tol <= r1 <= G[k, 1] + tol and 0.382 - tol <= r2 <= 0.886 + tol and
                            G[k, 2] * (1 - tol) <= r3 <= G[k, 3] * (1 + tol) and abs(r4 - G[k, 4]) <= tol):
                        done = zb[m - 1]; S[4, i] = 1; ST[4, i] = D - 0.1 * x
                        tg = D + 0.618 * (A - D); TG[4, i] = tg if tg > c[i] else np.nan
                        break


# ================================================================== 5. Gann
GANN = ('swing chart', 'hilo activator', '1x1 angle', '50% retracement', 'square of nine', 'time cycle')


@njit
def hilo(h, l, c, n_):
    """Gann HiLo activator: +1 above the average high, -1 below the average low, else unchanged."""
    n = len(c); o = np.zeros(n); sh = sl = 0.0; st = 0.0
    for i in range(n):
        if i >= n_:                     # averages of the n_ bars before this one
            if c[i] > sh / n_: st = 1.0
            elif c[i] < sl / n_: st = -1.0
        o[i] = st
        sh += h[i]; sl += l[i]
        if i >= n_: sh -= h[i - n_]; sl -= l[i - n_]
    return o


@njit
def swing_chart(h, l, c, nb_):
    """Gann's mechanical swing chart: the swing turns up after nb_ higher highs in a row and down after
    nb_ lower lows; the trend turns when a close passes the last swing top or bottom.
    Returns trend, last swing top, last swing bottom per bar."""
    n = len(c); tr = np.zeros(n); tp = np.full(n, np.nan); bt = np.full(n, np.nan)
    up = dn = 0; sw = 0; hi = h[0]; lo = l[0]; top = bot = np.nan; t = 0.0
    for i in range(1, n):
        up = up + 1 if h[i] > h[i - 1] else (up if h[i] == h[i - 1] else 0)
        dn = dn + 1 if l[i] < l[i - 1] else (dn if l[i] == l[i - 1] else 0)
        if sw >= 0: hi = max(hi, h[i])
        if sw <= 0: lo = min(lo, l[i])
        if sw <= 0 and up >= nb_ and not dn >= nb_:
            bot = lo; sw = 1; hi = h[i]
        elif sw >= 0 and dn >= nb_ and not up >= nb_:
            top = hi; sw = -1; lo = l[i]
        if top == top and c[i] > top: t = 1.0
        elif bot == bot and c[i] < bot: t = -1.0
        tr[i] = t; tp[i] = top; bt[i] = bot
    return tr, tp, bt


@njit
def gann(o, h, l, c, a, s, strend, sbot, hl, d, S, ST, TG):
    """strend, sbot: the swing chart (already mirrored for shorts); hl: HiLo state; d: +1 long, -1 short
    (the square of nine needs real prices)."""
    n = len(c); zb, zp, zh = zz_new(n); m = 0
    Zb, Zp, Zh = zz_new(n); M = 0; S3 = min(60, 3 * s)
    ang = half = sq = -1; af = False
    CY = np.array([30, 45, 60, 90, 120, 144, 180, 270, 360])
    for i in range(1, n):
        m, ch = zz(h, l, i, s, zb, zp, zh, m)
        M, _ = zz(h, l, i, S3, Zb, Zp, Zh, M)
        x = a[i]
        if x != x or a[i - 1] != a[i - 1]:
            continue
        if strend[i] > 0 and strend[i - 1] <= 0 and sbot[i] == sbot[i]:
            S[0, i] = 1; ST[0, i] = sbot[i] - 0.1 * x; TG[0, i] = np.nan
        if hl[i] > 0 and hl[i - 1] < 0:
            S[1, i] = 1; ST[1, i] = c[i] - 2.5 * x; TG[1, i] = np.nan
        hb, hp, _b, _p, _q, _r = last_swings(zb, zp, zh, m, True)
        lb, lp, _b, _p, _q, _r = last_swings(zb, zp, zh, m, False)
        # 1x1: the line falling from the last top by a fifth of an ATR a bar
        if hb >= 0:
            if hb != ang and hb >= lb:
                ang = hb; af = True
            if af and hb == ang:
                line = hp - 0.2 * a[hb] * (i - hb) if a[hb] == a[hb] else np.nan
                pl = line + 0.2 * a[hb]
                if c[i] > line and c[i - 1] <= pl:
                    af = False; lo = np.inf
                    for q in range(hb, i + 1): lo = min(lo, l[q])
                    S[2, i] = 1; ST[2, i] = lo - 0.1 * x; TG[2, i] = hp if hp > c[i] else np.nan
        # half of the last up leg
        if hb > lb >= 0 and hb != half and hp - lp >= 3 * x and l[i] <= (hp + lp) / 2:
            half = hb
            if c[i] > (hp + lp) / 2:
                S[3, i] = 1; ST[3, i] = hp - 0.75 * (hp - lp); TG[3, i] = hp
        # square of nine: one full turn (360 degrees) back from the last top, stop a half turn on
        if hb >= 0 and hb != sq:
            P = hp * d
            if P > 0:
                f = 1000.0 / 10.0 ** math.floor(math.log10(P)); r = math.sqrt(P * f)
                L1 = d * (r - d * 2.0) ** 2 / f; L2 = d * (r - d * 3.0) ** 2 / f; T1 = d * (r - d * 1.0) ** 2 / f
                if l[i] <= L1:
                    sq = hb
                    if c[i] > L1:
                        S[4, i] = 1; ST[4, i] = L2; TG[4, i] = T1 if T1 > c[i] else np.nan
        # time cycles counted from the last major turn: a fall into the date is bought
        if M > 0 and i > 10:
            age = i - Zb[M - 1]
            for q in range(len(CY)):
                if age == CY[q] and c[i] < c[i - 10] - 1.0 * x:
                    lo = np.inf
                    for t in range(i - 10, i + 1): lo = min(lo, l[t])
                    S[5, i] = 1; ST[5, i] = lo - 0.1 * x; TG[5, i] = np.nan


# ================================================================== 6. Volume spread analysis
VSA = ('stopping volume', 'no supply', 'spring', 'effort, no result', 'effort and result', 'test')


@njit
def vsa(o, h, l, c, v, a, rvt, vavg, hh, ll, ma, S, ST, TG):
    """rvt: volume counts as high from rvt x its 20-bar average; hh, ll: extremes of the 20 bars before;
    ma: 50-bar average of the close."""
    n = len(c); cl_bar = -1; cl_low = cl_high = 0.0; ns = -1
    for i in range(3, n):
        x = a[i - 1]
        if x != x or vavg[i] != vavg[i] or vavg[i] <= 0 or ll[i] != ll[i] or ma[i] != ma[i]:
            continue
        rv = v[i] / vavg[i]; sp = (h[i] - l[i]) / x; rg = h[i] - l[i]
        cp = (c[i] - l[i]) / rg if rg > 0 else 0.5
        # high volume on a wide bar at new lows that closes off them
        if rv >= rvt and sp >= 1.3 and l[i] < ll[i] and cp >= 0.5:
            S[0, i] = 1; ST[0, i] = l[i] - 0.1 * x; TG[0, i] = ma[i] if ma[i] > c[i] else np.nan
        # no supply: a narrow, quiet down bar in an uptrend, confirmed by a close above it
        if ns == i - 1 and c[i] > h[i - 1]:
            S[1, i] = 1; ST[1, i] = min(l[i], l[i - 1]) - 0.1 * x; TG[1, i] = hh[i] if hh[i] > c[i] else np.nan
        if c[i] < c[i - 1] and sp <= 0.8 and v[i] < v[i - 1] and v[i] < v[i - 2] and rv <= 1.0 / rvt + 0.35 and c[i] > ma[i] \
                and ma[i] > ma[i - 3]:
            ns = i
        # spring: through the 20-bar low and back, closing in the top third
        if l[i] < ll[i] and c[i] > ll[i] and cp >= 0.66 and rv >= rvt:
            S[2, i] = 1; ST[2, i] = l[i] - 0.1 * x; TG[2, i] = hh[i]
        # heavy volume, no ground gained, at new lows: selling is being absorbed
        if rv >= rvt and sp <= 0.8 and l[i] <= ll[i]:
            S[3, i] = 1; ST[3, i] = l[i] - 0.5 * x; TG[3, i] = ma[i] if ma[i] > c[i] else np.nan
        # heavy volume with result: a wide bar closing on its high above the 20-bar high
        if rv >= rvt and sp >= 1.3 and cp >= 0.7 and c[i] > hh[i]:
            S[4, i] = 1; ST[4, i] = l[i] - 0.1 * x; TG[4, i] = np.nan
        # test: a quiet dip back into a climax bar's range that closes well
        if cl_bar >= 0 and 3 <= i - cl_bar <= 40 and l[i] <= (cl_low + cl_high) / 2 and l[i] > cl_low and rv <= 0.8 and cp >= 0.5:
            S[5, i] = 1; ST[5, i] = cl_low - 0.1 * x; TG[5, i] = np.nan; cl_bar = -1
        if rv >= rvt and sp >= 1.3 and l[i] < ll[i] and cp >= 0.4:
            cl_bar = i; cl_low = l[i]; cl_high = h[i]
