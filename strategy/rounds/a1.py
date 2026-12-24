# sixteenth search: at which minutes after the hour the forecasts come true, for what the app trades and for what it holds. Choosing years only (z33_1.pkl, z33_2.pkl).
# usage: UNI=all a1.py book (the app's positions and trades on both stretches -> data/a1_K.npz) | drift [MINUTES]
import sys, time, os, glob
import numpy as np, pandas as pd, limits as L, engine2 as E2, rounds.z33 as Z, rounds.z36 as Y, rounds.z41 as T
D = Z.D; MIN = f"{L.HOME}/lim"
def book(k):      # what the app 0.25.0 wants (W), trades (Q) and holds (pos) every hour of a stretch
    f = f"{D}/a1_{k}.npz"
    if not os.path.exists(f):
        X = Z.load(k); p = Z.forecast(X, T.FROZEN["mix"]); W = np.nan_to_num(Y.trade(X, p, **T.FROZEN["set"])); net, _, Q = L.run(X["G"], W, *X["P"]["limit"], .2, 1); np.savez(f, p=p.astype(np.float32), W=W.astype(np.float32), Q=Q.astype(np.float32), net=net)
    return np.load(f)
def minutes(s, m):      # high, low, close of every minute of a coin's month, in a row; the tick
    f = f"{MIN}/{s}_{m}.npz"
    if not os.path.exists(f): return None
    z = np.load(f); return z["x"].reshape(-1, 3), float(z["tick"])
def _drift(a):      # sums over the trades of one coin's month: size x move from the hour's end to each minute after it, in the trade's direction
    k, s, i, m, N = a; z = minutes(s, m)
    if z is None: return None
    c = pd.Series(z[0][:, 2]).ffill(limit=120).values.astype(float); G, Q, a0, b0 = _S[k]; h0 = int((pd.Timestamp(m + "-01") - G["t0"]).total_seconds() // 3600); H = len(c) // 60; t = h0 + np.arange(H); ok = (t >= a0) & (t < b0) & (np.arange(H) * 60 + N < len(c)) & (np.arange(H) > 0); t = t[ok]; j = np.arange(H)[ok] * 60; q = Q[t, i]; w = np.abs(q) > 1e-6
    if not w.any(): return None
    t, j, q = t[w], j[w], q[w]; ref = c[j - 1]; M = c[j[:, None] + np.arange(N)] / ref[:, None] - 1; M = M - 0.; v = np.isfinite(M).all(1); q = q[v]; M = M[v]; big = np.abs(q); return (big[:, None] * np.sign(q)[:, None] * M).sum(0), big.sum(), len(q)
def _held(a):      # what the positions decided an hour before earn in each minute of the next hour, and by which hour of the day
    k, s, i, m, N = a; z = minutes(s, m)
    if z is None: return None
    c = pd.Series(z[0][:, 2]).ffill(limit=120).values.astype(float); G, W, a0, b0 = _S[k]; h0 = int((pd.Timestamp(m + "-01") - G["t0"]).total_seconds() // 3600); H = len(c) // 60; t = h0 + np.arange(H); ok = (t >= a0 + 1) & (t < b0) & (np.arange(H) > 0); t = t[ok]; j = np.arange(H)[ok] * 60; w = W[t - 1, i]; u = np.abs(w) > 1e-6
    if not u.any(): return None
    t, j, w = t[u], j[u], w[u]; g = c[j[:, None] + np.arange(60)] / c[j[:, None] + np.arange(60) - 1] - 1; g = np.where(np.isfinite(g), g, 0.); return (w[:, None] * g).sum(0), np.abs(w).sum()
if __name__ == "__main__":
    t = time.time()
    if sys.argv[1] == "book":
        for k in (1, 2): z = book(k); print(k, z["W"].shape, "gross", np.abs(z["W"]).sum(1)[-5000:].mean().round(2), round(time.time() - t), "s", flush=True)
    if sys.argv[1] == "drift":
        from multiprocessing import get_context
        N = int(sys.argv[2]) if sys.argv[2:] else 480; _S = {}; J = []
        for k in (1, 2):
            X = Z.load(k); G = X["G"]; a0, b0 = (int(np.searchsorted(G["t"], pd.Timestamp(X[q]))) for q in "AB"); _S[k] = ({"t0": pd.Timestamp(G["t"][0])}, np.load(f"{D}/a1_{k}.npz")["Q"], a0, min(b0, G["n"])); J += [(k, s, i, str(m), N) for m in pd.period_range(X["A"], pd.Timestamp(X["B"]) - pd.Timedelta(days=1), freq="M") for i, s in enumerate(G["syms"])]; del X
        with get_context("fork").Pool(4) as P: R = P.map(_drift, J, chunksize=20)
        for k in (1, 2):
            r = [x for j, x in zip(J, R) if j[0] == k and x is not None]; y = sum(x[0] for x in r) / sum(x[1] for x in r) * 1e4; print(f"stretch {k}: {sum(x[2] for x in r)} trades; moved the trade's way since the hour's end, bps, after minutes:", " ".join(f"{m}:{y[m - 1]:.1f}" for m in (sorted({1, 2, 3, 5, 7, 10, 15, 20, 30, 45, 60, 90, 120, 180, 240, 360, 480}) if not os.environ.get("FINE") else [55, 60, 61, 62, 63, 65, 70, 75, 80, 90, 100, 110, 119, 120, 121, 122, 123, 125, 130, 150, 170, 180, 181, 183, 185, 190, 210, 230, 240, 241, 243, 245, 250]) if m <= N), flush=True)
    if sys.argv[1] == "held":
        from multiprocessing import get_context
        _S = {}; J = []
        for k in (1, 2):
            X = Z.load(k); G = X["G"]; a0, b0 = (int(np.searchsorted(G["t"], pd.Timestamp(X[q]))) for q in "AB"); _S[k] = ({"t0": pd.Timestamp(G["t"][0])}, np.load(f"{D}/a1_{k}.npz")["W"], a0, min(b0, G["n"])); J += [(k, s, i, str(m), 60) for m in pd.period_range(X["A"], pd.Timestamp(X["B"]) - pd.Timedelta(days=1), freq="M") for i, s in enumerate(G["syms"])]; del X
        with get_context("fork").Pool(4) as P: R = P.map(_held, J, chunksize=20)
        for k in (1, 2):
            r = [x for j, x in zip(J, R) if j[0] == k and x is not None]; y = sum(x[0] for x in r); n = _S[k][3] - _S[k][2]; y = y / n * 1e4; print(f"stretch {k}: positions decided an hour before earn {y.sum():.2f} bps of the account an hour before costs; share of it by minute of the hour:", " ".join(f"{a}-{b}:{y[a:b].sum() / y.sum():.0%}" for a, b in ((0, 1), (1, 2), (2, 3), (3, 5), (5, 10), (10, 15), (15, 20), (20, 30), (30, 35), (35, 45), (45, 50), (50, 55), (55, 60))), flush=True)
    print(round(time.time() - t), "s")
