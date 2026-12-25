# three numbers for version 0.28.0. usage: UNI=small DATA=data/new END=2026-12-22 c3.py cost | c3.py stake | c3.py left
# cost: what each dollar traded costs the app's strategy in the backtest (fee and worse price, from the price at which each first order went out), by account and level of risk (needs c2.py make and c1.py 1)
# stake: $200 that takes the stake out once the trading money has doubled, against leaving all in; every day of the past as a start, hour by hour, each account trading as one of its size did (needs data/crash/stop_*.pkl of b3.py)
# left: the server or the key fails and nobody notices: the positions of an hour (a large account's) stay as they are for so long; hourly closes, January 2025 to November 2026, maintenance margin 2% (needs c2.py make and c1.py 1)
import os, sys, pickle; os.environ.setdefault("UNI", "small"); os.environ.setdefault("DATA", "data/new"); ARGS = sys.argv[1:]; sys.argv = ["x"]
import numpy as np, pandas as pd
def _cost(a):
    import rounds.c2 as C, rounds.b1 as B1
    k, money = a; X, p = _X; G = X["G"]; W = C.weights(X, p["1"], 1.5e6, k); o = {}; yr = pd.DatetimeIndex(G["t"]).year
    for r in ("limit", "2 bps through"):
        cb, cs = X["P"][r]; h, P, t4 = B1.small({**X, "P": {"limit": (cb, cs)}}, W, k, money, "2025-01-01", "2026-12-01"); P = P.astype(float); m = np.nan_to_num(G["r"][t4].astype(float)); d = P - np.vstack([np.zeros(P.shape[1]), P[:-1] * (1 + m[:-1]) / (1 + h.values[:-1, None])]); d[np.abs(d) < 1e-7] = 0; pay = np.nan_to_num(np.where(d > 0, d * cb[t4], -d * cs[t4])); y = yr[t4]
        o[r] = {v: f"{pay[y == v].sum() / np.abs(d[y == v]).sum() * 1e4:.2f} bps, traded {np.abs(d[y == v]).sum() / ((y == v).sum() / 24):.1f} times a day" for v in (2025, 2026)}
    return k, money, o
def cost():
    global _X; import rounds.c2 as C; from multiprocessing import get_context; _X = C.load(("1",))
    with get_context("fork").Pool(4) as P:
        for k, money, o in P.imap(_cost, [(k, m) for m in (200., 1000.) for k in (2., 1.)]): print({2.: "Max", 1.: "Normal"}[k], f"${money:.0f}", o, flush=True)
def stake(money=200., days=(30, 60, 91, 182, 365), A=None, names=("Max", "High", "Normal")):      # A: level -> size of the account -> its hourly returns in pieces, by default those of b3.py
    if A is None:
        A = {}
        for q in (1, 2, 3):
            for n, m, h, _ in pickle.load(open(f"data/crash/stop_{q}.pkl", "rb")): A.setdefault(n, {}).setdefault(m, []).append(h)
    for n in names:
        S = np.array(sorted(A[n])); H = np.stack([pd.concat(A[n][m]).astype(float).values for m in S], 1); t = pd.concat(A[n][S[0]]).index
        for a, b in (("2021-07-01", "2025-01-01"), ("2025-01-01", "2026-12-01"), ("2026-01-01", "2026-12-01")):
            x = H[(t >= a) & (t < b)]; N = len(x) // 24; s0 = np.arange(N) * 24; v = np.full((2, N), money); out = np.zeros(N); when = np.full(N, np.nan); low = np.full((2, N), money); R = {}; ends = {}
            for i in range(len(x)):
                on = s0 <= i; c = np.interp(np.log(np.maximum(v, 1.)), np.log(S), np.arange(len(S))); j = np.minimum(c.astype(int), len(S) - 2); f = c - j; v = np.where(on, v * (1 + x[i][j] * (1 - f) + x[i][j + 1] * f), v); go = on & (out == 0) & (v[1] >= 2 * money); v[1, go] -= money; out[go] = money; when[go] = (i - s0[go]) / 24; low = np.minimum(low, v + np.stack([out * 0, out]))
                for d in days:
                    k = np.where(s0 + d * 24 == i + 1)[0]
                    for q in k: ends.setdefault(d, []).append((v[0, q], v[1, q] + out[q], out[q] > 0, low[0, q], low[1, q]))
            print(f"\n{n}, starts {a} to {b}: stake out after {np.nanmedian(when):.0f} days in the middle, not by the end for {np.mean(~np.isfinite(when)):.0%} of the starts")
            for d in days:
                if d in ends: e = np.array(ends[d], float); print(f"   after {d} days ({len(e)} starts): stake out in {e[:, 2].mean():.0%}; all left in, middle ${np.median(e[:, 0]):,.0f}, worst ${e[:, 0].min():,.0f} | stake out: ${np.median(e[:, 1]):,.0f}, worst ${e[:, 1].min():,.0f}; under $200: {np.mean(e[:, 0] < money):.0%} | {np.mean(e[:, 1] < money):.0%}")
def left(G=None, books=None):      # books: name -> positions of every hour of G, by default those of the app 0.28.0
    if G is None: import rounds.c2 as C; X, p = C.load(("1",)); G = X["G"]; books = {n: C.weights(X, p["1"], 1.5e6, k) for k, n in ((2., "Max"), (1., "Normal"))}
    a, b = (int(np.searchsorted(G["t"], pd.Timestamp(x))) for x in ("2025-01-01", "2026-12-01")); raw = np.nan_to_num(G["r"][a:b]).astype(np.float64); z = np.zeros((1, raw.shape[1])); L = np.vstack([z, np.cumsum(np.log1p(np.clip(raw, -.99, None)), 0)]); F = np.vstack([z, np.cumsum(np.nan_to_num(G["pay"][a:b]).astype(np.float64), 0)])
    for n, W in books.items():
        W = W[a:b].astype(np.float64)
        for H in (24, 72, 168):
            end = []; dead = 0
            for s in range(0, len(W) - H, 7):
                i = np.where(W[s] != 0)[0]; w = W[s][i]; x = np.expm1(L[s + 1:s + H + 1][:, i] - L[s, i]); e = 1 + x @ w - (F[s + 1:s + H + 1][:, i] - F[s, i]) @ w; d = (e <= .02 * ((1 + x) @ np.abs(w))).any(); dead += d; end.append(-1. if d else e[-1] - 1)
            print(f"{n} left alone for {H} h: on average {np.mean(end):+.0%}, one in 20 worse than {np.quantile(end, .05):+.0%}, one in 100 {np.quantile(end, .01):+.0%}, worst {min(end):+.0%}; wiped out {dead} of {len(end)} ({dead / len(end):.2%})", flush=True)
if __name__ == "__main__": {"cost": cost, "stake": stake, "left": left}[ARGS[0]]()
