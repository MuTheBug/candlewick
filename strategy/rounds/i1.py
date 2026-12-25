# twenty-first search (PROTOCOL21.md): classic indicators and Wyckoff's readings, each on three time scales, for every coin of the app's universe every 4 hours. Choosing years only.
# usage: UNI=all i1.py make K (once for K = 1, 2; needs data/e1_K.npz of rounds/e1.py -> /dev/shm/i1_K_F.npy, i1_K.npz) | i1.py look
import os, sys, time; os.environ.setdefault("UNI", "all"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, numba as nb
D = "data/new"; R = "/dev/shm/i1"; T0 = pd.Timestamp("2020-01-01"); WARM = 24 * 200; BARS = (1, 4, 24); SPANS = (72, 240, 720)      # bars of 1, 4 and 24 hours; trading ranges of 3, 10 and 30 days
@nb.njit(cache=True)
def ema(x, k, a, first=0):      # over bars of k hours that end now: each of the k clocks for itself. first: bars before it counts
    y = np.full(len(x), np.nan); n = np.zeros(len(x))
    for t in range(len(x)):
        p = y[t - k] if t >= k else np.nan; m = n[t - k] if t >= k else 0
        if x[t] == x[t]: y[t] = x[t] if p != p else p + max(a, 1 / (m + 1)) * (x[t] - p); n[t] = m + 1
        else: y[t] = p; n[t] = m
    for t in range(len(x)):
        if n[t] < first: y[t] = np.nan
    return y
@nb.njit(cache=True)
def roll(x, w, up):      # highest (up) or lowest of the last w hours
    n = len(x); o = np.full(n, np.nan); q = np.zeros(n, np.int64); a = 0; b = 0
    for t in range(n):
        if x[t] == x[t]:
            while b > a and ((x[q[b - 1]] <= x[t]) if up else (x[q[b - 1]] >= x[t])): b -= 1
            q[b] = t; b += 1
        while b > a and q[a] <= t - w: a += 1
        if b > a: o[t] = x[q[a]]
    return o
@nb.njit(cache=True)
def since(x, w, up):      # hours since then
    n = len(x); o = np.full(n, np.nan); q = np.zeros(n, np.int64); a = 0; b = 0
    for t in range(n):
        if x[t] == x[t]:
            while b > a and ((x[q[b - 1]] <= x[t]) if up else (x[q[b - 1]] >= x[t])): b -= 1
            q[b] = t; b += 1
        while b > a and q[a] <= t - w: a += 1
        if b > a: o[t] = t - q[a]
    return o
@nb.njit(cache=True)
def lagged(x, k): o = np.full(len(x), np.nan); o[k:] = x[:-k]; return o
@nb.njit(cache=True)
def msum(x, k, m):      # sum over the last m bars of k hours, one value a bar; nan where one is missing
    o = np.full(len(x), np.nan)
    for t in range((m - 1) * k, len(x)):
        s = 0.
        for j in range(m): s += x[t - j * k]
        o[t] = s
    return o
IND = ["RSI 14", "MACD line", "MACD histogram", "Bollinger place", "Bollinger squeeze", "Stochastic %D", "ADX", "DI+ less DI-", "MFI 14", "CMF 20", "OBV slope 20", "Aroon 25", "Ichimoku cloud", "Ichimoku lines", "EMA 20/50", "EMA 50/200", "Supertrend", "Supertrend room", "Keltner place", "RSI divergence"]
@nb.njit(cache=True)
def classic(c, h, l, v, vol, k):      # logs of the prices, turnover by the hour, usual daily move
    n = len(c); o = np.full((20, n), np.nan); u = vol * np.sqrt(k / 24.); p = lagged(c, k); d = c - p; up = np.where(d > 0, d, 0.) + 0 * d; dn = np.where(d < 0, -d, 0.) + 0 * d; au = ema(up, k, 1 / 14, 14); ad = ema(dn, k, 1 / 14, 14); rsi = au / (au + ad + 1e-12); o[0] = rsi - .5
    m = ema(c, k, 2 / 13, 26) - ema(c, k, 2 / 27, 26); s = ema(m, k, 2 / 10, 9); o[1] = m / u; o[2] = (m - s) / u
    a = msum(c, k, 20) / 20; sd = np.sqrt(np.maximum(msum(c * c, k, 20) / 20 - a * a, 0.)) + 1e-9; o[3] = (c - a) / (2 * sd); o[4] = np.log(sd / (ema(sd, k, 2 / 121, 30) + 1e-9))
    H = roll(h, k, True); L = roll(l, k, False); V = np.zeros(n); q = 0.
    for t in range(n):
        q += v[t]
        if t >= k: q -= v[t - k]
        V[t] = max(q, 0.)
    hh = roll(h, 14 * k, True); ll = roll(l, 14 * k, False); o[5] = msum((c - ll) / (hh - ll + 1e-9), k, 3) / 3 - .5
    pH = lagged(H, k); pL = lagged(L, k); tr = np.maximum(H, p) - np.minimum(L, p); x = H - pH; y = pL - L; dp = np.where((x > y) & (x > 0), x, 0.) + 0 * x; dm = np.where((y > x) & (y > 0), y, 0.) + 0 * x; atr = ema(tr, k, 1 / 14, 14) + 1e-9; dip = ema(dp, k, 1 / 14, 14) / atr; dim = ema(dm, k, 1 / 14, 14) / atr; dx = np.abs(dip - dim) / (dip + dim + 1e-9); o[6] = ema(dx, k, 1 / 14, 14); o[7] = dip - dim
    tp = (H + L + c) / 3; dt = tp - lagged(tp, k); f = np.where(dt > 0, V, 0.) + 0 * dt; g = np.where(dt < 0, V, 0.) + 0 * dt; f14 = msum(f, k, 14); g14 = msum(g, k, 14); o[8] = f14 / (f14 + g14 + 1.) - .5
    V20 = msum(V, k, 20) + 1.; clv = (2 * c - H - L) / (H - L + 1e-9); o[9] = msum(clv * V, k, 20) / V20; o[10] = msum(np.sign(d) * V, k, 20) / V20; o[11] = (since(l, 25 * k, False) - since(h, 25 * k, True)) / (25. * k)
    T = (roll(h, 9 * k, True) + roll(l, 9 * k, False)) / 2; K = (roll(h, 26 * k, True) + roll(l, 26 * k, False)) / 2; A = lagged((T + K) / 2, 26 * k); B = lagged((roll(h, 52 * k, True) + roll(l, 52 * k, False)) / 2, 26 * k); top = np.maximum(A, B); bot = np.minimum(A, B); o[12] = np.where(c > top, c - top, np.where(c < bot, c - bot, 0.)) / u + 0 * A * B; o[13] = (T - K) / u
    e20 = ema(c, k, 2 / 21, 20); e50 = ema(c, k, 2 / 51, 50); o[14] = (e20 - e50) / u; o[15] = (e50 - ema(c, k, 2 / 201, 100)) / u
    at = ema(tr, k, 1 / 10, 10) + 1e-9; mid = (H + L) / 2; fu = np.full(n, np.nan); fl = np.full(n, np.nan); st = np.zeros(n)
    for t in range(n):
        a1 = mid[t] + 3 * at[t]; b1 = mid[t] - 3 * at[t]; j = t - k
        if not a1 == a1: continue
        if j < 0 or fu[j] != fu[j]: fu[t] = a1; fl[t] = b1; st[t] = 1.; continue
        fu[t] = a1 if a1 < fu[j] or c[j] > fu[j] else fu[j]; fl[t] = b1 if b1 > fl[j] or c[j] < fl[j] else fl[j]; st[t] = (-1. if c[t] < fl[t] else 1.) if st[j] > 0 else (1. if c[t] > fu[t] else -1.)
        o[16, t] = st[t]; o[17, t] = (c[t] - (fl[t] if st[t] > 0 else fu[t])) / at[t]
    o[18] = (c - e20) / (2 * at)
    w = 40 * k; cl = roll(c, w, False); ch = roll(c, w, True); r1 = roll(rsi, w, False); r2 = roll(rsi, w, True); o[19] = np.where(c < cl + u, rsi - r1, 0.) - np.where(c > ch - u, r2 - rsi, 0.) + 0 * cl      # near its low with a stronger RSI, less near its high with a weaker one
    return o
WYC = ["height of the range", "place", "move before", "flat", "accumulation +, distribution -", "spring", "upthrust", "spring less upthrust, little volume", "breakout, much volume", "breakout after accumulation", "effort", "effort without result, at the low +", "move with volume", "volume at the top against the bottom", "volume on rises", "volume dries up", "holds when the market falls", "joins when it rises", "time in the range", "tests of the low", "tests of the high", "last point of support", "net buying, recent", "net buying, in the range"]
@nb.njit(cache=True, parallel=True)
def wyckoff(rt, ri, c, h, l, v, b, m, beta, vol, S):      # c, h, l: logs [hour, coin]; v turnover, b of it bought at market; m: the average coin's hourly move
    d = S // 10; O = np.full((len(rt), 24), np.nan, np.float32)
    for n in nb.prange(len(rt)):
        t = rt[n]; i = ri[n]; a = t - d - S + 1; u = vol[t, i] / np.sqrt(24.); o = O[n]
        if a < 1 or not (c[a - 1, i] == c[a - 1, i]) or not u > 0: continue
        hi = -1e9; lo = 1e9; vs = 0.; vup = 0.; vdn = 0.; bs = 0.; good = 0
        for s in range(a, t - d + 1):
            if not c[s, i] == c[s, i]: continue
            good += 1; hi = max(hi, h[s, i]); lo = min(lo, l[s, i]); q = v[s, i]; vs += q; bs += b[s, i]; r = c[s, i] - c[s - 1, i]
            if r > 0: vup += q
            elif r < 0: vdn += q
        g = hi - lo
        if good < .9 * S or g <= 0 or vs <= 0: continue
        vt = 0.; nt = 0; vb = 0.; nbm = 0; q1 = 0.; q4 = 0.; tl = 0; th = 0; wl = False; wh = False; dnm = 0.; upm = 0.
        for s in range(a, t - d + 1):
            x = (c[s, i] - lo) / g; q = v[s, i]
            if x > .8: vt += q; nt += 1
            if x < .2: vb += q; nbm += 1
            if x > .8 and not wh: th += 1; wh = True
            if x < .5: wh = False
            if x < .2 and not wl: tl += 1; wl = True
            if x > .5: wl = False
            if s < a + S // 4: q1 += q
            if s > t - d - S // 4: q4 += q
            e = (c[s, i] - c[s - 1, i]) - beta[t, i] * m[s]
            if e == e:
                if m[s] < 0: dnm += e
                else: upm += e
        rh = -1e9; rl = 1e9; vd = 0.; bd = 0.
        for s in range(t - d + 1, t + 1): rh = max(rh, h[s, i]); rl = min(rl, l[s, i]); vd += v[s, i]; bd += b[s, i]
        now = c[t, i]; pos = (now - lo) / g; volr = np.log((vd / d + 1.) / (vs / S + 1.)); f = a - 1 - 2 * S; mv = (now - c[t - d, i]) / (u * np.sqrt(d))
        while f < a - 1 and (f < 0 or not c[f, i] == c[f, i]): f += 1
        before = (c[a - 1, i] - c[f, i]) / (u * np.sqrt(2. * S)) if a - 1 - f >= S // 2 else np.nan; before = min(max(before, -4.), 4.); flat = 1 - abs(c[t - d, i] - c[a - 1, i]) / g; score = -flat * before; sp = max(lo - rl, 0.) / g if now > lo else 0.; ut = max(rh - hi, 0.) / g if now < hi else 0.; inside = 0; seen = 0
        for s in range(max(0, t - 3 * S), t + 1):
            if c[s, i] == c[s, i]: seen += 1; inside += lo <= c[s, i] <= hi
        o[0] = g / (u * np.sqrt(S)); o[1] = min(max(pos, -.5), 1.5); o[2] = before; o[3] = flat; o[4] = score; o[5] = min(sp, 1.); o[6] = min(ut, 1.); o[7] = (o[5] - o[6]) * np.exp(-volr); out = min(max(pos - 1, 0.), 1.) - min(max(-pos, 0.), 1.); o[8] = out * np.exp(min(volr, 2.)); o[9] = max(out, 0.) * max(score, 0.) + min(out, 0.) * max(-score, 0.) if score == score else np.nan
        o[10] = volr; o[11] = (volr - abs(mv) + .8) * (.5 - o[1]) * 2; o[12] = min(max(mv, -4.), 4.) * np.exp(min(volr, 2.)); o[13] = np.log((vt / nt + 1.) / (vb / nbm + 1.)) if nt and nbm else np.nan; o[14] = (vup - vdn) / vs; o[15] = np.log((q4 + 1.) / (q1 + 1.)); o[16] = dnm / (u * np.sqrt(S)); o[17] = upm / (u * np.sqrt(S)); o[18] = inside / max(seen, 1); o[19] = tl; o[20] = th
        w = S // 3; a2 = t - w - S + 1
        if a2 >= 1:
            H2 = -1e9; L2 = 1e9; rm = -1e9; rn = 1e9
            for s in range(a2, t - w + 1):
                if c[s, i] == c[s, i]: H2 = max(H2, h[s, i]); L2 = min(L2, l[s, i])
            for s in range(t - w + 1, t + 1): rm = max(rm, c[s, i]); rn = min(rn, c[s, i])
            g2 = H2 - L2
            if g2 > 0: p2 = (now - L2) / g2; o[21] = ((rm > H2) * max(1 - abs(p2 - 1) / .3, 0.) - (rn < L2) * max(1 - abs(p2) / .3, 0.)) * np.exp(-max(volr, -2.))
        o[22] = 2 * bd / max(vd, 1.) - 1; o[23] = 2 * bs / vs - 1
    return O
def average(z, c, k0):      # the average coin of the universe as one more coin: its closes in logs, its turnover
    U = np.zeros(c.shape, bool); U[k0:] = z["U"]; U[:k0] = z["U"][0]; r = np.diff(c, axis=0, prepend=np.nan); m = np.nan_to_num(np.nanmean(np.where(U, r, np.nan), 1)); return m, np.cumsum(m), U
def make(q):
    t0 = time.time(); z = dict(np.load(f"data/e1_{q}.npz", allow_pickle=True)); S = list(np.load(f"{D}/panel.npz", allow_pickle=True)["syms"]); ix = {s: i for i, s in enumerate(S)}; j = np.array([ix[s] for s in z["syms"]]); k = int((pd.Timestamp(z["t"][0]) - T0) // pd.Timedelta(hours=1)) - 1; a = max(0, k - WARM); k0 = k - a; n = len(z["t"]); o = np.argsort(j); back = np.argsort(o)
    A = {f: np.asarray(np.load(f"{D}/h_{f}.npy", mmap_mode="r")[a:k + n][:, j[o]][:, back], np.float64) for f in ("c", "h", "l", "qv", "tb")}; c, h, l = (np.log(A[f]) for f in "chl"); assert np.nanmax(np.abs(A["c"][k0:] / z["close"] - 1)) < 1e-5; v, b = np.nan_to_num(A["qv"]), np.nan_to_num(A["tb"]); m, x, U = average(z, c, k0); print("candles", c.shape, "bought at market", round(float(b.sum() / v.sum()), 3), round(time.time() - t0), "s", flush=True)
    N = c.shape[1]; add = lambda y, e: np.column_stack([y, e]); c, h, l = add(c, x), add(h, x), add(l, x); v, b = add(v, (v * U).sum(1)), add(b, (b * U).sum(1)); full = lambda y, e: add(np.vstack([np.repeat(y[:1], k0, 0), y]).astype(np.float64), e); vol = full(z["vol"], pd.Series(m).ewm(halflife=720, min_periods=200).std().bfill().values * 24 ** .5); beta = full(np.where(np.isfinite(z["beta"]), z["beta"], 1.), np.ones(len(c)))
    w = z["U"] & np.isfinite(z["mix"]) & (z["t"] >= np.datetime64(z["A"].item()))[:, None]; w[np.arange(n) % 4 != 3] = False; w[n - 49:] = False; t, i = np.nonzero(w); rt, ri = (t + k0).astype(np.int64), i.astype(np.int64); names = [f"{x}, {b_} h" for b_ in BARS for x in IND] + [f"{x}, {s // 24} d" for s in SPANS for x in WYC]; ctx = [f"{w_}: {WYC[f]}, {s // 24} d" for w_ in ("Bitcoin", "average coin") for s in SPANS for f in (1, 2, 3, 4, 10)]; F = np.lib.format.open_memmap(f"{R}_{q}_F.npy", "w+", np.float32, (len(t), len(names) + len(ctx)))
    import concurrent.futures as cf
    def one(a_): bi, g = a_; O = classic(c[:, g], h[:, g], l[:, g], v[:, g], vol[:, g], BARS[bi]); r = ri == g; F[r, bi * 20:bi * 20 + 20] = O[:, rt[r]].T
    classic(c[:3000, 0], h[:3000, 0], l[:3000, 0], v[:3000, 0], vol[:3000, 0], 1)
    for bi in range(3): [one((bi, g)) for g in range(N)]
    print("classic", round(time.time() - t0), "s", flush=True); at = np.unique(rt); M = np.zeros((len(at), len(ctx)), np.float32)
    for si, s in enumerate(SPANS):
        F[:, 60 + si * 24:84 + si * 24] = wyckoff(rt, ri, c, h, l, v, b, m, beta, vol, s)
        for wi, g in enumerate((int(z["btc"]), N)): O = wyckoff(at, np.full(len(at), g), c, h, l, v, b, m, beta, vol, s); M[:, (wi * 3 + si) * 5:(wi * 3 + si) * 5 + 5] = O[:, [1, 2, 3, 4, 10]]
    F[:, len(names):] = M[np.searchsorted(at, rt)]; F.flush(); print("Wyckoff", round(time.time() - t0), "s", flush=True)
    import rounds.e1 as E1; Y = {f"y{H}": np.clip(E1.own(E1.ahead(z, H), z["U"])[t, i], -4, 4).astype(np.float32) for H in (4, 12, 24, 48)}; np.savez(f"{R}_{q}.npz", t=t, i=i, names=np.array(names + ctx), mix=E1.own(z["mix"], z["U"])[t, i].astype(np.float32), time=z["t"][t], ctx=M, at=at - k0, **Y); print(q, F.shape, "missing", round(float(np.isnan(F[::50]).mean()), 3), round(time.time() - t0), "s")
def look():
    P = [dict(np.load(f"{R}_{q}.npz", allow_pickle=True)) | {"F": np.load(f"{R}_{q}_F.npy", mmap_mode="r")} for q in (1, 2)]; names = list(P[0]["names"]); T = []
    for z in P:
        mo = pd.factorize(pd.DatetimeIndex(z["time"]).strftime("%Y-%m"))[0]; hr = pd.factorize(z["t"])[0]; cnt = np.bincount(hr); b = z["mix"].astype(np.float64); own = lambda x: x - (np.bincount(hr, x) / cnt)[hr]; b = own(b); E = {}
        for H in (12, 24): y = own(np.nan_to_num(z[f"y{H}"]).astype(np.float64)); E[H] = (y, y - (y * b).sum() / (b * b).sum() * b)
        o = []
        for f in range(len(names)):
            x = z["F"][:, f].astype(np.float64); lo, hi = np.nanpercentile(x[::20], [1, 99]); x = np.clip(np.where(np.isfinite(x), x, np.nanmedian(x[::20])), lo, hi); x = own(x); s = x.std()
            if s < 1e-9: o.append((0,) * 6); continue
            xb = x - (x * b).sum() / (b * b).sum() * b; r = []
            for H in (12, 24): y, e = E[H]; m = np.bincount(mo, xb * e) / np.sqrt(np.bincount(mo, xb * xb) * np.bincount(mo, e * e)); r += [(x * y).sum() / np.sqrt((x * x).sum() * (y * y).sum()), m.mean(), m.mean() / m.std() * len(m) ** .5]
            o.append(r)
        T.append(np.array(o, float)); print("the forecasts themselves over 12 and 24 h:", *[f"{(b * E[H][0]).sum() / np.sqrt((b * b).sum() * (E[H][0] ** 2).sum()):.4f}" for H in (12, 24)], len(b), "rows")
    a, b = T; k = len(IND) * 3 + len(WYC) * 3; s = np.sign(a[:k, 1]) * np.sign(b[:k, 1]) * np.minimum(np.abs(a[:k, 2]), np.abs(b[:k, 2])); print("\nworth alone / beyond the forecasts (t by months), next 12 h: 2021-23, 2024 | next 24 h: 2021-23, 2024; the 25 that hold best in both, then the rest of the list by its sign"); f = lambda r, h: f"{r[h]:+.3f}/{r[h + 1]:+.4f} ({r[h + 2]:+.1f})"
    for j in np.argsort(-s)[:25]: print(f"{names[j]:52s} {f(a[j], 0)}, {f(b[j], 0)} | {f(a[j], 3)}, {f(b[j], 3)}")
    for n, r in (("classic", slice(0, 60)), ("Wyckoff", slice(60, k))): u, w = a[r], b[r]; print(f"{n}: {len(u)} readings; beyond the forecasts with |t| >= 2 in 2021-23: {(np.abs(u[:, 2]) >= 2).sum()}, in 2024: {(np.abs(w[:, 2]) >= 2).sum()}, in both with the same sign: {((np.abs(u[:, 2]) >= 2) & (np.abs(w[:, 2]) >= 2) & (np.sign(u[:, 1]) == np.sign(w[:, 1]))).sum()} (by luck about {len(u) * .05 * .05 / 2:.1f}); likeness of the two columns {np.corrcoef(u[:, 1], w[:, 1])[0, 1]:+.2f}")
if __name__ == "__main__":
    t0 = time.time(); make(int(ARGS[1])) if ARGS[0] == "make" else look(); print(round(time.time() - t0), "s")
