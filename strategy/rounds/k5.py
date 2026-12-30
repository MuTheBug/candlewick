# twenty-third search (PROTOCOL23.md, item 3): the notices that passed (rounds/k4.py) as a tilt of the forecast. A coin with a notice gets, for so many hours, what earlier notices of its kind brought a day (beyond the forecast, in usual moves, shrunk by n / (n + 10)); known only from outcomes that were over before.
# usage: UNI=all k5.py path GROUP (hour by hour after the notice) | k5.py show HOURS[,HOURS..] GROUP[+GROUP] ... [KIND=app: forecasts of the app's kind of models, from 2022]
import os, sys, time; os.environ.setdefault("UNI", "all"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, rounds.z33 as Z, rounds.a3 as A3, rounds.g2 as G2, rounds.k4 as K4, limits as L, engine2 as E2
SHORT = {"won": "listing in won", "warned": "warning at Upbit or Bithumb", "bin": "delisting at Binance", "tag": "warning at Binance"}; N0 = 10; COSTS = ("limit", "2 bps through"); LEVEL = {**G2.MAX, **({"target": 1.2} if os.environ.get("LEVEL") == "Extreme" else {})}
def base(k): return np.load(f"{Z.D}/a1_{k}.npz")["p"].astype(float) if os.environ.get("KIND") != "app" else np.load(f"/dev/shm/i7_{k}.npy").astype(float)
def sums(X):      # running sums: what each coin brought beyond Bitcoin's part and the mean coin, funding included
    G = X["G"]; b = np.where(np.isfinite(G["beta"]), G["beta"], 1.); U = K4.Z1.universe(G, 400, 1.5e6); n = np.maximum(U.sum(1), 1)[:, None]; x = np.nan_to_num(G["r"]) - b * np.nan_to_num(G["r"])[:, [G["btc"]]]; x = x - np.where(U, x, 0.).sum(1)[:, None] / n - np.nan_to_num(G["pay"]); return U, np.cumsum(np.vstack([np.zeros(x.shape[1]), x]), 0)
def tilt(X, p, group, H, known=None):      # what to add to the forecasts, [hour, coin], in their units; the record goes on from `known` (sum, number) and is handed back
    G = X["G"]; U, C = sums(X); T = len(p); m, ok, v = E2.neutral(G, np.where(U, p, np.nan) * G["vol"]); vol = np.where(np.isfinite(G["vol"]), G["vol"], np.nan); N = notices(X, group); N = N[np.isfinite(vol[N.t.values, N.i.values])]; o = np.zeros(p.shape); s, n = known or (0., 0); done = []; rows = []
    for t, d in N.groupby("t"):      # hour by hour: first the notices whose H hours are over by then, then what that says
        for q in [q for q in done if q[0] + H <= t]: s += q[1]; n += 1; done.remove(q)
        a = s / n * n / (n + N0) if n else 0.; i = d.i.values; live = U[t, i] & ok[t, i]; e = min(t + H, T)
        for j in i: o[t:e, j] = a      # a coin whose market opens to the app later joins then
        if live.any() and t + H <= T: j = i[live]; y = C[e, j] - C[t, j] - BRINGS * m[t, j] * (H / 24) ** .6; done.append((t, float(np.mean(y / vol[t, j] / (H / 24)))))      # a day's worth, in usual moves
        rows.append((t, a, int(live.sum())))
    for q in done: s += q[1]; n += 1
    return o / BRINGS, (s, n), rows
BRINGS = .65      # what a unit of forecast brings in the next 24 hours (k4.py: .56 | .82)
def notices(X, group):
    G = X["G"]; at = K4.coin(G["syms"]); T = pd.DatetimeIndex(G["t"]).values.astype("datetime64[ms]").astype(np.int64); N = K4.notices(); N = N[(N.group == group) & (N.ms >= T[0]) & (N.ms < T[-1])]; i = np.array([at.get(t, -1) for t in N.ticker]); t = np.searchsorted(T, N.ms.values + 60000); return N.assign(t=t, i=i)[(i >= 0) & (t < len(T))]
def width(G, p): m, U, v = E2.neutral(G, p * G["vol"]); return np.sqrt((np.where(U, m / v, 0.) ** 2).sum(1) / np.maximum(U.sum(1), 1))
def one(j):
    name, k = j; X = _X[k]; G = X["G"]; p = _P[name, k]; W = np.nan_to_num(A3.trade(X, p, **{**G2.SET, **LEVEL})); o = {}
    for c in COSTS: net, _, tr = L.run(G, W, *X["P"][c], .2, 1); o[c] = E2.day(G, net, X["A"] if os.environ.get("KIND") != "app" else ("2022-01-01", "2024-01-01")[k - 1], X["B"])
    return j, o
if __name__ == "__main__":
    t0 = time.time(); WHAT, *ARGS = ARGS
    if WHAT == "path":
        g = SHORT[ARGS[0]]
        for k in (1, 2):
            X = Z.load(k); U, C = sums(X); N = notices(X, g); a = int(np.searchsorted(X["G"]["t"], pd.Timestamp(X["A"]))); N = N[N.t >= a]; t, i = N.t.values, N.i.values; w = U[t, i] & (t + 168 < len(U)); N, t, i = N[w], t[w], i[w]; back = np.maximum(t - 24, 0); h = (0, 1, 2, 4, 8, 12, 24, 48, 72, 120, 168, 240); print(f"stretch {k}: {len(N)} notices; the 24 hours before the first decision {np.mean(C[t, i] - C[back, i]) * 100:+.1f}%; from it on, mean % after hours: " + " ".join(f"{q}:{np.mean(C[np.minimum(t + q, len(U)), i] - C[t, i]) * 100:+.1f}" for q in h) + " | middle: " + " ".join(f"{q}:{np.median(C[np.minimum(t + q, len(U)), i] - C[t, i]) * 100:+.1f}" for q in h[6:]))
            up = C[t, i] - C[np.maximum(t - 2, 0), i]; y = C[np.minimum(t + 168, len(U)), i] - C[t, i]
            for n, q in (("Upbit", N.exchange == "upbit"), ("Bithumb", N.exchange == "bithumb"), ("up over 10% in the two hours before the decision", up > .1), ("less", up <= .1)): q = np.asarray(q); print(f"      {n}: {q.sum()} notices, 168 hours {y[q].mean() * 100 if q.any() else np.nan:+.1f}%, {np.mean(y[q] < 0) if q.any() else np.nan:.0%} fell, worst rise {y[q].max() * 100 if q.any() else np.nan:+.0f}%")
        sys.exit()
    from multiprocessing import get_context
    _X = {k: Z.load(k) for k in (1, 2)}; _P = {}; NAMES = ["the app"]
    for k in (1, 2): _P["the app", k] = base(k)
    for g in ARGS[1:]:
        for H in map(int, ARGS[0].split(",")):
            n = f"{g} {H} h"; NAMES.append(n); add = {1: 0., 2: 0.}; said = []
            for q in g.split("+"):
                known = None
                for k in (1, 2): o, known, rows = tilt(_X[k], _P["the app", k], SHORT[q], H, known); add[k] = add[k] + o; said.append(f"{q} {('21-23', '2024')[k - 1]}: {sum(r[2] > 0 for r in rows)} hours, tilt at last {rows[-1][1] if rows else 0:+.2f} usual moves a day")
            for k in (1, 2): p = _P["the app", k]; r = p + add[k]; _P[n, k] = r * np.nan_to_num(width(_X[k]["G"], p) / np.maximum(width(_X[k]["G"], r), 1e-12), nan=1.)[:, None]
            print(n, "|", "; ".join(said), flush=True)
    with get_context("fork").Pool(int(os.environ.get("PROCS", "2"))) as Q: O = dict(Q.imap_unordered(one, [(n, k) for k in (1, 2) for n in NAMES]))
    YR = (("21-23", 1, None), ("2024", 2, None)) if os.environ.get("KIND") != "app" else (("2022", 1, "2022"), ("2023", 1, "2023"), ("2024", 2, None)); print(("Extreme" if LEVEL["target"] > 1 else "Max") + ": a month, Sharpe, worst fall by stretch; over all: gain in Sharpe at equal swings against the app (luck p)")
    for c in COSTS:
        print(c)
        for n in NAMES: D = [(O[n, k][c] if y is None else O[n, k][c][y]) for _, k, y in YR]; B = [(O["the app", k][c] if y is None else O["the app", k][c][y]) for _, k, y in YR]; print(f"   {n:20s} " + " | ".join(f"{t} {G2.month(d):+.1%} {d.mean() / d.std() * 365 ** .5:.2f} {-G2.T.fall(d):.0%}" for (t, _, _), d in zip(YR, D)) + ("" if n == "the app" else " || %+.2f (%.3f)" % G2.T.luck(pd.concat(D), pd.concat(B)) + ("   better in each" if all(G2.month(x) > G2.month(y) and x.mean() / x.std() > y.mean() / y.std() for x, y in zip(D, B)) else "")), flush=True)
    print(round(time.time() - t0), "s")
