"""Eleventh search: the second engine on an hourly clock. Row t = what is known when hour t has closed, at T0 + (t + 1) h; orders are filled two minutes later at the minute price.
grid(end) -> prices, returns from fill to fill, funding, volatility, costs, universe, daily correlations;   raw(...) -> the engine's positions;   sized(...) -> scaled to 40% volatility with the app's caps;   sim(...) -> hourly profit after costs"""
import os, numpy as np, pandas as pd, numba as nb, tails as TL, old as O, fetch_minutes as FM
D, T0, FEE = TL.D, TL.T0, 5.5e-4; np.seterr(all="ignore")
UNI = os.environ.get("UNI", ""); TAG = f"_{UNI}" if UNI else ""      # which coins: the app's 100 most traded over $10M a day, or "wide": 200 over $3M
def load(end): return TL.load(end, *TL.UNIS[UNI])
KEEP = f"_{UNI}" if UNI in ("all", "small") else ""      # the minute numbers of the widest set are kept apart
def minutes(G, fields, back=0):      # [hour, coin] arrays of fields of the minute files; NaN where there is none. Kept in data/g2_<field>_<hours>.npy
    n = G["n"]; o = {}; miss = []
    for f in fields:
        p = f"{D}/g2_{f}_{n}{KEEP}.npy"
        if os.path.exists(p) and np.load(p, mmap_mode="r").shape == (n, len(G["syms"])): o[f] = np.load(p, mmap_mode="r")
        else: miss.append(f)
    if miss:
        ix = [FM.FIELDS.index(f) for f in miss]; A = {f: np.full((n, len(G["syms"])), np.nan, np.float32) for f in miss}; at = {s: i for i, s in enumerate(G["syms"])}
        for f in sorted(os.listdir(f"{D}/m5")):
            s, m = f[:-4].rsplit("_", 1); h0 = int((pd.Timestamp(m + "-01") - T0).total_seconds() // 3600)
            if s not in at or h0 >= n or f.endswith(".tmp.npy"): continue
            x = np.load(f"{D}/m5/{f}", mmap_mode="r"); k = min(len(x), n - h0); y = np.asarray(x[:k][:, ix])
            for j, g in enumerate(miss): A[g][h0:h0 + k, at[s]] = y[:, j]
        for g in miss: np.save(f"{D}/g2_{g}_{n}{KEEP}.npy", A[g]); o[g] = A[g]
    return o
def grid(end, coins=None):
    G = load(end); n = G["n"]; U = G["U"]; k = U.any(0); k[[list(G["syms"]).index(s) for s in ("BTCUSDT", "ETHUSDT")]] = True; full = G["syms"]; m2 = np.array(minutes(G, ["m2"])["m2"])
    c = pd.DataFrame(G["c"]).ffill(limit=72).values.astype(float); pf = np.full(c.shape, np.nan); pf[:-1] = np.where(np.isfinite(m2[1:]), m2[1:], c[:-1]); pf[-1] = c[-1]; pf = np.where(np.isfinite(c), pf, np.nan)      # the fill for a decision at row t
    r = np.zeros_like(pf); r[:-1] = np.nan_to_num(pf[1:] / pf[:-1] - 1); pay = np.zeros_like(pf); pay[:-1] = G["fund"][1:]; o = {q: G[q][:, k] if G[q].ndim == 2 else G[q] for q in ("c", "live", "h", "l", "qv", "fund", "U", "adv", "age", "slip")}
    o.update(syms=full[k], t=G["t"], n=n, pf=pf[:, k], r=r[:, k], pay=pay[:, k], have=np.isfinite(m2[:, k]), at=np.where(k)[0]); o["cost"] = FEE + o["slip"]; o["btc"], o["eth"] = [list(o["syms"]).index(s) for s in ("BTCUSDT", "ETHUSDT")]
    lc = np.log(o["c"][3::4]); r4 = np.diff(lc, axis=0, prepend=np.nan); r4 = np.where(o["live"][3::4], r4, np.nan); x = pd.DataFrame(r4); e = lambda y, h, q: y.ewm(halflife=h, min_periods=q); vol = np.sqrt(e(x ** 2, 120, 42).mean() * 6).clip(lower=.01); m = x[o["btc"]]; beta = e(x, 180, 90).cov(m).div(e(m, 180, 90).var(), axis=0).clip(.2, 2.5).fillna(1.); up = lambda y: np.repeat(np.asarray(y, float), 4, 0)
    f = lambda y: np.vstack([np.full((3, y.shape[1]), np.nan), y])[:n]      # a 4-hour bar's value from its close on
    o["vol"], o["beta"], o["r4"] = f(up(vol)), f(up(beta)), r4; return o
@nb.njit(cache=True, fastmath=False)
def corr(z, live, hl, every, s):      # correlations of the 4-hour moves, forgetting half every `hl` bars, one matrix per `every` bars; s: how far towards one common movement
    T, N = z.shape; a = .5 ** (1 / hl); S = np.zeros((N, N)); W = np.zeros((N, N)); K = T // every + 1; out = np.zeros((K, N, N), np.float32)
    for t in range(T):
        for i in range(N):
            for j in range(i + 1):
                S[i, j] *= a; W[i, j] *= a
                if live[t, i] and live[t, j]: S[i, j] += z[t, i] * z[t, j]; W[i, j] += 1
        if (t + 1) % every == 0:
            q = (t + 1) // every; C = np.zeros((N, N))
            for i in range(N):
                for j in range(i + 1): d = np.sqrt((S[i, i] / max(W[i, i], 1e-9)) * (S[j, j] / max(W[j, j], 1e-9))); C[i, j] = C[j, i] = min(max(S[i, j] / max(W[i, j], 1e-9) / d, -.95), .98) if W[i, j] > 30 and d > 0 else np.nan
            b = np.zeros(N)      # one common movement: loadings from the average correlation
            tot = 0.; cnt = 0
            for i in range(N):
                u = 0.; v = 0
                for j in range(N):
                    if j != i and C[i, j] == C[i, j]: u += C[i, j]; v += 1
                b[i] = u / v if v else .5
                if v: tot += b[i]; cnt += 1
            m = np.sqrt(max(tot / max(cnt, 1), .01))
            for i in range(N): b[i] = min(max(b[i] / m, .05), .97)
            for i in range(N):
                for j in range(N): one = b[i] * b[j]; out[q, i, j] = 1. if i == j else (one if C[i, j] != C[i, j] else (1 - s) * C[i, j] + s * one)
    return out
@nb.njit(cache=True)
def raw(mu, sg, cost, r, ok, C, per, kap, g, step, first, sweeps):      # each coin moves only to the edge of the zone where trading pays; with C the risk counted is that of the whole book. C: one matrix per `per` rows (empty: every coin on its own)
    T, N = mu.shape; W = np.zeros((T, N)); w = np.zeros(N); corr_ = C.shape[0] > 0
    for t in range(T):
        if (t + 1) % step == first:
            if corr_:
                q = (t + 1) // per; act = np.where(ok[t] | (w != 0))[0]
                for i in act:
                    if not ok[t, i]: w[i] = 0.
                w0 = w.copy()
                for _ in range(sweeps):
                    big = 0.
                    for i in act:
                        if not ok[t, i]: continue
                        s = 0.
                        for j in act: s += C[q, i, j] * w[j] * sg[t, j]
                        si = sg[t, i]; v = g * si * si; h = mu[t, i] - g * si * (s - w[i] * si); a = (h - kap * cost[t, i]) / v; b = (h + kap * cost[t, i]) / v; x = a if w0[i] < a else (b if w0[i] > b else w0[i]); big = max(big, abs(x - w[i]) * si); w[i] = x
                    if big < 1e-7: break
            else:
                for i in range(N):
                    if not ok[t, i]: w[i] = 0.; continue
                    v = g * sg[t, i] ** 2; a = (mu[t, i] - kap * cost[t, i]) / v; b = (mu[t, i] + kap * cost[t, i]) / v
                    if w[i] < a: w[i] = a
                    elif w[i] > b: w[i] = b
        W[t] = w
        for i in range(N): w[i] *= 1 + r[t, i]
    return W
@nb.njit(cache=True)
def _cap(w, k, major, mw, ms, mg):
    g = 0.
    for i in range(len(w)): lo = -mw if major[i] else -ms; x = min(max(w[i] * k, lo), mw); w[i] = x; g += abs(x)
    c = min(1., mg / max(g, 1e-9))
    for i in range(len(w)): w[i] *= c
def major(G): m = np.zeros(len(G["syms"]), bool); m[[G["btc"], G["eth"]]] = True; return m
def scale(G, W, target=.4, hl=30):      # from the volatility of its own profit over 4 hours, known two bars later, as in the app
    x = (W * (G["r"] - G["pay"])).sum(1); on = np.abs(W).sum(1) > 0; J = (len(x) - 3) // 4; f = lambda y: y[3:3 + 4 * J].reshape(J, 4); v = pd.Series(f(x).sum(1)).where(f(on).any(1)).ewm(halflife=hl * 6, min_periods=120).std().shift(2) * (365 * 6) ** .5; k = (target / v).fillna(0).clip(upper=1e3).values; o = np.zeros(len(x)); o[3:3 + 4 * J] = np.repeat(k, 4); o[3 + 4 * J:] = k[-1]; return o
@nb.njit(cache=True)
def _sized(W, k, major, mw, ms, mg):
    o = W.copy()
    for t in range(len(W)): _cap(o[t], k[t], major, mw, ms, mg)
    return o
def sized(G, W, target=.4, mw=.25, ms=.05, mg=3.): return _sized(W, scale(G, W, target), major(G), mw, ms, mg)
@nb.njit(cache=True)
def _sim(W, r, pay, c, band, trade):
    T, N = W.shape; cur = np.zeros(N); net = np.zeros(T); cost = np.zeros(T); turn = np.zeros(T); H = np.zeros((T, N), np.float32)
    for t in range(T):
        g = 0.; k = 0.; d = 0.
        for i in range(N):
            x = W[t, i]; n = cur[i]
            if trade[t] and (abs(x - n) > band * max(abs(x), 1e-9) or x == 0 or (x > 0) != (n > 0)): n = x
            q = abs(n - cur[i]); d += q; k += q * c[t, i]; g += n * (r[t, i] - pay[t, i]); cur[i] = n; H[t, i] = n
        net[t] = g - k; cost[t] = k; turn[t] = d; e = max(1 + net[t], .05)
        for i in range(N): cur[i] *= (1 + r[t, i]) / e
    return net, cost, turn, H
def sim(G, W, mult=1., band=.2, step=1, first=0): tr = (np.arange(G["n"]) + 1) % step == first; return dict(zip(("net", "cost", "turn", "W"), _sim(np.nan_to_num(W), G["r"], G["pay"], G["cost"].astype(float) * mult, band, tr)))
def day(G, net, a, b): d = (1 + pd.Series(net, G["t"])).resample("D").prod() - 1; return d[pd.Timestamp(a):pd.Timestamp(b) - pd.Timedelta(days=1)]
def onto(G, Z, p):      # forecasts of (hour, coin) rows as an [hour, coin] array
    ix = {s: i for i, s in enumerate(G["syms"])}; c = np.array([ix.get(s, -1) for s in Z["syms"]])[Z["ci"]]; k = (c >= 0) & (Z["ti"] < G["n"]) & np.isfinite(p); o = np.full(G["U"].shape, np.nan); o[Z["ti"][k], c[k]] = p[k]; return o
def neutral(G, x):      # takes out the part that would bet on Bitcoin's moves; x: expected return over a day
    U = np.isfinite(x) & np.isfinite(G["pf"]); v = np.where(np.isfinite(G["vol"]), G["vol"], 1.); b = np.where(np.isfinite(G["beta"]), G["beta"], 1.); q = np.where(U, 1 / v ** 2, 0.); m = np.where(U, x, 0.); k = (q * b * m).sum(1) / np.maximum((q * b * b).sum(1), 1e-12); return np.where(U, m - k[:, None] * b, 0.), U, v
def book(G):      # the app's daily targets: decided at 00:00, held until the next one
    z = np.load(f"{D}/u8_w.npz", allow_pickle=True); W = z["W"]; ix = {s: i for i, s in enumerate(z["syms"])}; c = np.array([ix.get(s, -1) for s in G["syms"]]); W = np.where(c >= 0, W[:, c], 0.); k = ((G["t"] - T0) // pd.Timedelta(days=1)).values - 1; return np.where((k >= 0)[:, None], W[np.clip(k, 0, len(W) - 1)], 0.)
def mend(C, low=.05): L, V = np.linalg.eigh(C); K = (V * np.maximum(L, low)) @ V.T; d = np.sqrt(np.diag(K)); return K / np.outer(d, d)      # correlations estimated pair by pair need not fit together
def corrs(G, hl=180, every=6, s=.3, low=.05):      # one matrix a day, only between the coins in the universe around that day
    z = G["r4"] / np.vstack([np.full((1, G["r4"].shape[1]), np.nan), G["vol"][3::4][:-1]]) * 6 ** .5; live = np.isfinite(z); C = corr(np.where(live, np.clip(z, -5, 5), 0.), live, float(hl), every, s); per = every * 4; U = G["U"]
    for q in range(len(C)):
        act = np.where(U[max(0, (q - 1) * per):(q + 1) * per].any(0))[0]; M = np.eye(C.shape[1], dtype=np.float32)
        if len(act): M[np.ix_(act, act)] = mend(C[q][np.ix_(act, act)].astype(float), low)
        C[q] = M
    return C, per
def own(M, U, step=4):      # 1 / sqrt of the diagonal of the inverse: the share of a coin's movement that its peers do not explain, one row an hour
    C, per = M; o = np.full(U.shape, np.nan)
    for q in range(len(C)):
        a, b = max(0, q * per - 1), min(len(U), (q + 1) * per - 1); act = np.where(U[a:b].any(0))[0]
        if len(act) and b > a: o[a:b, act] = 1 / np.sqrt(np.diag(np.linalg.inv(C[q][np.ix_(act, act)].astype(float))))
    return o
def together(M, x, U, step=4):      # x: desired position of each coin in units of its risk -> the return forecasts that ask for just that, given what moves together
    C, per = M; o = np.zeros(x.shape); y = np.where(U, np.nan_to_num(x), 0.)
    for t in range(step - 1, len(x), step):
        k = np.where(U[t])[0]
        if len(k): c = C[(t + 1) // per][np.ix_(k, k)]; b = c.sum(1); z = y[t, k]; o[t, k] = c @ (z - b @ z / b.sum())      # no bet on what moves them all
    return o
def say(tag, d, s=None, G=None, a=None, b=None, d2=None):
    e = np.cumprod(1 + d.values); m = (1 + d).groupby(d.index.strftime("%Y-%m")).prod() - 1; yr = " ".join(f"{O.sr(d[str(y)]):+.1f}" for y in sorted(set(d.index.year))); x = ""
    if s is not None: k = (G["t"] >= a) & (G["t"] < b); x = f" | traded {s['turn'][k].sum() / k.sum() * 24:.2f} a day, costs {s['cost'][k].sum() / k.sum() * 24 * 30.4:.1%}/mo, gross {np.abs(s['W'][k]).sum(1).mean():.1f}, {(np.abs(s['W'][k]) > 1e-4).sum(1).mean():.0f} coins"
    z = f", 2x costs SR {O.sr(d2):.2f} {np.prod(1 + d2.values) ** (30.4375 / len(d2)) - 1:+.1%}/mo" if d2 is not None else ""; print(f"{tag:44s} SR {O.sr(d):.2f} ({yr}) {e[-1] ** (30.4375 / len(e)) - 1:+.1%}/mo, worst month {m.min():+.0%}, fall {(e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min():.0%}{z}{x}", flush=True); return d
@nb.njit(cache=True)
def _ewm(s, x, a):      # pandas ewm(adjust=True).std(), one value at a time. s: mean, variance, sum w, sum w2, w, n
    k = 1 - a
    if s[5] == 0: s[0] = x; s[1] = 0.; s[2] = 1.; s[3] = 1.; s[4] = 1.; s[5] = 1; return
    s[2] *= k; s[3] *= k * k; s[4] *= k; o = s[0]; w = s[4]; s[0] = (w * o + x) / (w + 1); s[1] = (w * (s[1] + (o - s[0]) ** 2) + (x - s[0]) ** 2) / (w + 1); s[2] += 1; s[3] += 1; s[4] += 1; s[5] += 1
@nb.njit(cache=True)
def _sd(s, need):
    if s[5] < need: return np.nan
    n = s[2] * s[2]; d = n - s[3]; return np.sqrt(n / d * s[1]) if d > 0 else np.nan
@nb.njit(cache=True)
def whole(mu, sg, cost, r, pay, ok, C, per, kap, g, step, major, target, mw, ms, mg, inside, sweeps, band, trade_cost):      # positions, volatility and caps in one pass. inside: the caps are known to the optimiser. Marks every 4 hours for the volatility
    T, N = mu.shape; w = np.zeros(N); E = np.zeros((T, N), np.float32); st = np.zeros(6); al = 1 - np.exp(-np.log(2.) / 180); ann = np.sqrt(365. * 6); k = 0.; x1 = np.nan; x2 = np.nan; blk = 0.; on = False; use = C.shape[0] > 0; w0 = np.zeros(N); sc = np.zeros(T); e = np.zeros(N)
    for t in range(T):
        if (t + 1) % 4 == 0:      # a 4-hour block of its own profit has just closed (known two blocks later, as in the app)
            if x2 == x2: _ewm(st, x2, al)
            x2 = x1; x1 = blk if on else np.nan; blk = 0.; on = False; v = _sd(st, 120) * ann; k = min(target / v, 1e3) if v == v and v > 0 else 0.
        if (t + 1) % step == 0:
            hi = mw / k if inside and k > 0 else 1e9; act = np.where(ok[t] | (w != 0))[0]
            for i in act:
                if not ok[t, i]: w[i] = 0.
            for i in act: w0[i] = w[i]
            for _ in range(sweeps if use or inside else 1):
                big = 0.
                for i in act:
                    if not ok[t, i]: continue
                    si = sg[t, i]; s = 0.
                    if use:
                        q = (t + 1) // per
                        for j in act: s += C[q, i, j] * w[j] * sg[t, j]
                        s -= w[i] * si
                    v = g * si * si; h = mu[t, i] - g * si * s; a = (h - kap * cost[t, i]) / v; b = (h + kap * cost[t, i]) / v; x = a if w0[i] < a else (b if w0[i] > b else w0[i]); lo = -hi if major[i] else -hi * ms / mw; x = min(max(x, lo), hi); big = max(big, abs(x - w[i]) * si); w[i] = x
                if big < 1e-7: break
        gr = 0.
        for i in range(N): lo = -mw if major[i] else -ms; e[i] = min(max(w[i] * k, lo), mw); gr += abs(e[i])
        f = min(1., mg / max(gr, 1e-9)); sc[t] = k
        for i in range(N): E[t, i] = e[i] * f
        for i in range(N):
            if w[i] != 0: blk += w[i] * (r[t, i] - pay[t, i]); on = True; w[i] *= 1 + r[t, i]
    return E, sc
def build(G, mu, v, U, step=4, kap=1.5, C=None, inside=True, target=.4, mw=.25, ms=.05, mg=3., g=20., sweeps=40, cost=None):
    M, per = C if C is not None else (np.zeros((0, 1, 1), np.float32), 1); return whole(mu, v, G["cost"].astype(float) if cost is None else cost, G["r"], G["pay"], U, M, per, kap, g, step, major(G), target, mw, ms, mg, inside, sweeps, .2, 0.)[0].astype(float)
