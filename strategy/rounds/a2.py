# sixteenth search: orders. What each trade of the app costs in different ways (sooner, at market, patiently), and whether the last minutes tell which way is best for it.
# usage: UNI=all a2.py make (the trades with the minutes around them -> data/a2_K.npz) | ways | learn
import sys, time, os
import numpy as np, pandas as pd, numba as nb, limits as L, rounds.z33 as Z, rounds.a1 as A
D = Z.D; BACK = [1, 2, 3, 5, 10, 15, 30, 60]; WAYS = {"limit from minute 2, 15 min, then market (now)": (2, 15), "limit from minute 1": (1, 15), "limit at once": (0, 15), "limit from minute 2, 30 min": (2, 30), "limit from minute 2, 58 min": (2, 58)}
def _one(a):
    k, s, i, m = a; z = A.minutes(s, m)
    if z is None: return None
    x, tick = z; n = len(x); c = pd.Series(x[:, 2]).ffill(limit=120).values.astype(float); G, Q, a0, b0 = _S[k]; H = n // 60; t = int((pd.Timestamp(m + "-01") - G["t0"]).total_seconds() // 3600) + np.arange(H); j = np.arange(H) * 60; ok = (t >= a0) & (t < b0) & (j >= 60) & (j + 60 <= n); t, j = t[ok], j[ok]; q = Q[t, i]; w = (np.abs(q) > 1e-6) & np.isfinite(G["pf"][t, i]) & np.isfinite(c[j - 1]) & np.isfinite(c[j + 1]); t, j, q = t[w], j[w], q[w]
    if not len(t): return None
    pf = G["pf"][t, i].astype(float); sd = np.sign(q).astype(float); X = np.stack([x[a:a + 60] for a in j]).astype(np.float32); tk = np.full(len(t), tick); slip = G["cost"][t, i] - L.TAKER; o = []
    for first, last in WAYS.values(): p0 = c[j + first - 1]; f, lim, mins = L.fill(X, p0, tk, sd, 0., 1, last, 0., first); o.append(f + sd * (p0 / pf - 1) + np.where(lim, L.MAKER, L.TAKER + slip))
    for first in (0, 1, 2): o.append(sd * (c[j + first - 1] / pf - 1) + L.TAKER + slip)      # at market at once
    back = np.stack([sd * (c[j + 1] / c[np.maximum(j + 1 - b, 0)] - 1) for b in BACK], 1); go = np.stack([sd * (c[j + 1 + b] / c[j + 1] - 1) for b in (5, 15, 30, 57)], 1)
    return np.column_stack([t, np.full(len(t), i), q, np.array(o).T, back, go, tk / pf, slip, G["vol"][t, i]])
def btc(k): return None
if __name__ == "__main__":
    t = time.time(); NAMES = ["t", "i", "q"] + [f"way{j}" for j in range(len(WAYS))] + ["mk0", "mk1", "mk2"] + [f"b{b}" for b in BACK] + ["f5", "f15", "f30", "f57", "tick", "slip", "vol"]
    if sys.argv[1] == "make":
        from multiprocessing import get_context
        _S = {}
        for k in (1, 2):
            X = Z.load(k); G = X["G"]; a0, b0 = (int(np.searchsorted(G["t"], pd.Timestamp(X[q]))) for q in "AB"); _S[k] = ({"t0": pd.Timestamp(G["t"][0]), **{q: G[q].astype(np.float32) for q in ("pf", "cost", "vol")}}, np.load(f"{D}/a1_{k}.npz")["Q"], a0, min(b0, G["n"])); J = [(k, s, i, str(m)) for m in pd.period_range(X["A"], pd.Timestamp(X["B"]) - pd.Timedelta(days=1), freq="M") for i, s in enumerate(G["syms"])]; del X
            with get_context("fork").Pool(4) as P: R = [x for x in P.map(_one, J, chunksize=20) if x is not None]
            R = np.concatenate(R); R = R[np.lexsort((R[:, 1], R[:, 0]))]; np.savez(f"{D}/a2_{k}.npz", x=R.astype(np.float64), names=NAMES); print(k, R.shape, round(time.time() - t), "s", flush=True)
    if sys.argv[1] in ("make", "ways"):
        for k in (1, 2):
            z = np.load(f"{D}/a2_{k}.npz"); x = pd.DataFrame(z["x"], columns=z["names"]); w = np.abs(x.q); a = lambda y: np.average(y, weights=w) * 1e4; print(f"stretch {k}: {len(x)} trades, cost in bps (weighted by size): " + " | ".join(f"{n}: {a(x[f'way{j}']):.2f}" for j, n in enumerate(WAYS)) + " | at market at the hour's end, 1, 2 minutes later: " + " ".join(f"{a(x[q]):.2f}" for q in ("mk0", "mk1", "mk2")) + f" | slippage counted {a(x.slip):.2f}, tick {a(x.tick):.2f} | price goes the trade's way after 5, 15, 30, 57 min: " + " ".join(f"{a(x[q]):.2f}" for q in ("f5", "f15", "f30", "f57")), flush=True)
    print(round(time.time() - t), "s")
