"""Both engines and the daily book through one optimiser, the way the app runs it from 0.24.0 on (reference for src/auto/learned.cpp): at one decision, from the last 200 days of hourly candles, funding and premium, and the daily book's last weights. Nothing else is remembered.
1 forecasts of the first engine (appengine.py, 100 coins) and of the second (second.py, 200 coins over $3M a day), their mean. The second reads open interest and the share of accounts that are long; if Bybit's numbers do not look like the ones it learned from (learn2.looks), the version fitted without them takes its place  2 replay of the last 90 days: the book's wish becomes a forecast in the engine's own units (measured, as in the test, by what the forecasts alone make in the first hour after each decision, which counts the book for about a third of the risk), a coin moves only when what is expected pays 0.7 times the cost, sized to 40% volatility inside the caps"""
import numpy as np, pandas as pd, numba as nb, second as S2, tails as TL, relearn as RL, learn as L, learn2 as L2, appengine as A, rounds.x5 as X5, rounds.w4 as W4
HOURS, ROWS, KAP, RISK, SHARE = A.HOURS, A.ROWS, .7, 20., .5; np.seterr(all="ignore")
def narrow(G, top=100, least=1e7):      # of the 200 coins over $3M a day (G["U"]) the first engine's 100 over $10M, as tails.load(end) picks them
    n = G["n"]; d = n // 24; adv = np.vstack([G["adv"][24::24], np.zeros((1, G["adv"].shape[1]))])[:d]; age = np.cumsum(np.isfinite(G["c"][23::24][:d]), 0); ok = (adv >= least) & (age >= 14); rk = np.where(ok, -adv, np.inf).argsort(1).argsort(1); U = ok & (rk < top); return np.concatenate([np.zeros((24, U.shape[1]), bool), np.repeat(U, 24, 0)])[:n] & np.isfinite(G["c"])
CROWD = 3600      # hours of open interest and accounts the app reads: 150 days
def last_known(x): x = np.array(x, np.float32); x[:HOURS - CROWD] = np.nan; return x
def window(G, U1, pr, i, keep=None, crowd=None):      # G: tails.load(end, 200, 14, 3e6), U1: narrow(G), pr: relearn.premium(G), i: the last closed hour, crowd: rounds.w4.crowd_data(G)
    a = i + 1 - HOURS; keep = (G["U"][a:i + 1] | U1[a:i + 1]).any(0) if keep is None else keep; W = A.window(G, pr, i, keep); W["U1"] = U1[a:i + 1][:, np.where(keep)[0]] & np.isfinite(W["c"])
    if crowd is not None: W["interest"], W["accounts"] = (np.array(x[a:i + 1][:, np.where(keep)[0]], np.float32) * np.float32(k) for x, k in zip(crowd, (TL.LIQ, 1.))); W["interest"], W["accounts"] = last_known(W["interest"]), last_known(W["accounts"])      # Bybit's share of the turnover, and of the open interest
    return W
def based(W, U): return TL.base({k: W[k] for k in ("c", "h", "l", "live", "adv", "age", "t")} | dict(U=U, qv=np.nan_to_num(W["qv"]), fund=np.nan_to_num(W["fund"]), n=HOURS))
def table(W, U, rows, second):      # inputs of the coins of U at those decisions -> rows, names, hour, coin
    B = based(W, U); X, names, hi, ci, _ = RL.inputs(B, W["prem"], rows)
    if second:
        f, ti, cj, _ = S2.field(B, rows, warm=10 ** 6); k = pd.Series(np.arange(len(hi)), pd.MultiIndex.from_arrays([hi, ci])).reindex(pd.MultiIndex.from_arrays([ti, cj])).values; Z = np.full((len(X), f.shape[1]), np.nan, np.float32); Z[k] = f; C = W4.crowd(B, hi, ci, (W["interest"], W["accounts"])); X = np.hstack([X, Z] + [np.where(np.isfinite(x), x, np.nan).astype(np.float32)[:, None] for x in C.values()]); names = names + S2.FIELD + list(C)
    return X, names, hi, ci
def forecasts(W, F1, F2, F3, rows=None):      # at each decision of the replay: what a day is expected to bring, in units of the coin's daily volatility: first engine, second engine with open interest (F2), without it (F3)
    s = np.arange(HOURS)[3::4][-ROWS:] if rows is None else rows; on = lambda q, hi, ci: (lambda p: (p.__setitem__((hi // 4, ci), q), p)[1])(np.full((HOURS // 4, len(W["syms"])), np.nan))
    X, n, hi, ci = table(W, W["U1"], s, False); assert n == F1["names"]; q = L.predict(F1, X); o = dict(first=on(q, hi, ci), X1=X, hi1=hi, ci1=ci, q1=q); X, n, hi, ci = table(W, W["U"], s, True); assert n == F2["names"] and n[:len(F3["names"])] == F3["names"]; a, b = L2.predict(F2, X, hi), L2.predict(F3, X[:, :len(F3["names"])], hi); o.update(second=on(a, hi, ci), plain=on(b, hi, ci), X2=X, hi2=hi, ci2=ci, q2=a, q3=b); return o
@nb.njit(cache=True)
def _replay(mu, U, vol, live, cost, r, pay, first, bk, major, ts, n, kap, g, share, target, mw, ms, mg):      # first: what a position makes in the first hour after each decision
    T, N = mu.shape; out = np.zeros((len(ts), N)); sc = np.zeros((len(ts), 2)); al = 1 - np.exp(-np.log(2.) / 180); ann = np.sqrt(365. * 6)
    for q in range(len(ts)):
        t = ts[q]; w = np.zeros(N); e = np.zeros(N); a_ = np.zeros(6); b_ = np.zeros(6); x1 = x2 = y1 = y2 = y0 = np.nan
        for u in range(max(0, t - n), t + 1):
            if x2 == x2: X5.step(a_, x2, al)
            if y2 == y2: X5.step(b_, y2, al)
            y2 = y1; y1 = y0; s = X5.sdev(a_, 120) * ann; ke = min(target / s, 1e3) if s == s and s > 0 else 0.; s = X5.sdev(b_, 120) * ann; k = min(target / s, 1e3) if s == s and s > 0 else 0.; hi = mw / k if k > 0 else 1e9; pw = 0.; py = 0.; on = False; oy = False
            for i in range(N):
                v = vol[u, i] if vol[u, i] == vol[u, i] else 1.; un = g * v * v; wish = mu[u, i] / un if U[u, i] else 0.; want = bk[u, i] / ke if ke > 0 else 0.; pw += wish * first[u, i]; on = on or wish != 0
                if not ((U[u, i] or want != 0) and live[u, i] and vol[u, i] == vol[u, i]): w[i] = 0.; continue
                m = ((1 - share) * mu[u, i] if U[u, i] else 0.) + share * un * want; d = kap * (1 - share) * cost[u, i]; w[i] = min(max(w[i], (m - d) / un), (m + d) / un); w[i] = min(max(w[i], -hi if major[i] else -hi * ms / mw), hi)
            if u == t: e[:] = w; X5.capped(e, k, major, mw, ms, mg); out[q] = e; sc[q, 0] = ke; sc[q, 1] = k
            for i in range(N): py += w[i] * (r[u, i] - pay[u, i]); oy = oy or w[i] != 0
            x2 = x1; x1 = pw if on else np.nan; y0 = py if oy else np.nan
            for i in range(N): w[i] *= 1 + r[u, i]
    return out, sc
def bars(W):      # as appengine.grid, but held from the decision on: funding of the four hours after it, and what the first of them brings
    g = A.grid(W); adv = W["adv"][3::4].astype(float); g["cost"] = 5.5e-4 + np.clip(3e-4 * np.sqrt(1e8 / np.maximum(adv, 1e4)), 1e-4, 50e-4); return held(g, W["c"].astype(float), W["fund"])
def held(g, c, fund):
    n = len(c); f = np.nan_to_num(fund).astype(float); s = np.vstack([np.zeros((1, f.shape[1])), np.cumsum(f, 0)]); i = 4 * np.arange(n // 4) + 3; g["pay"] = s[np.minimum(i + 5, n)] - s[i + 1]; k = np.minimum(i + 1, n - 1); g["first"] = np.nan_to_num(c[k] / c[i] - 1) - np.where((i + 1 < n)[:, None], f[k], 0.); return g
def both(p1, p2): return np.where(np.isfinite(p1) & np.isfinite(p2), .5 * p1 + .5 * p2, np.where(np.isfinite(p2), p2, p1))
def decide(W, F1, F2, F3, book, target=.4, mw=.25, ms=.05, mg=3.):      # book: the daily book's weights at each 4-hour decision [HOURS / 4, coins]
    g = bars(W); f = forecasts(W, F1, F2, F3); see = L2.looks(F2, f["X2"], f["q2"], f["q3"]); p = np.where(W["U1"][3::4], both(f["first"], f["second" if see["used"] else "plain"]), np.nan); mu, U, v = A.neutral(p * np.where(np.isfinite(g["vol"]), g["vol"], np.nan), g); major = np.isin(W["syms"], ("BTCUSDT", "ETHUSDT")); T = len(mu)
    w, sc = _replay(mu, U, g["vol"], g["live"], g["cost"], g["r"], g["pay"], g["first"], np.nan_to_num(book.astype(float)), major, np.array([T - 1]), ROWS - 1, KAP, RISK, SHARE, target, mw, ms, mg); return dict(weights=w[0], engine_scale=sc[0, 0], scale=sc[0, 1], mu=mu, grid=g, U=U, looks=see, **f)
