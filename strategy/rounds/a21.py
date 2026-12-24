# sixteenth search, for the app: do the two sets of models (with open interest and accounts, and without) stay alike when both learn for two years? The app goes by the second set when their forecasts of 60 days are less than .7 alike: that must come from Bybit's numbers, not from the learning. Models of January 2025, rows of every fourth hour, the app's own rule (learn3.py learning).
# usage: UNI=all DATA=data/new END=2026-12-22 a21.py FULL PLAIN      (files of learn3.py write with AS=2025-01-01, the second one with NOOI=1 after its fits)
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, numba as nb, second_fit as SF, learn3 as L3, appengine3 as A, rounds.z10 as Z10, rounds.z21 as Z21
@nb.njit(cache=True)
def walk(X, f, m, l, r, th, o):      # one tree: the leaf of every row (learn.tree_sum)
    for i in range(len(X)):
        a = 0
        while a >= 0:
            x = X[i, f[a]]; mt = m[a] >> 1; x = 0. if np.isnan(x) and mt != 2 else x; gone = np.isnan(x) if mt == 2 else (mt == 1 and abs(x) <= 1e-35); a = l[a] if (((m[a] & 1) != 0) if gone else x <= th[a]) else r[a]
        o[i] = ~a
def leaves(M, X):
    o = np.empty((len(M), len(X)), np.uint8)
    for t, (nd, _) in enumerate(M): walk(X, nd["f"].copy(), nd["m"].copy(), nd["l"].astype(np.int64), nd["r"].astype(np.int64), nd["t"].copy(), o[t])
    return o
if __name__ == "__main__":
    t = time.time(); L3.leaves = leaves; Z, _ = SF.table("2026-12-22"); P, names = Z10.inputs(Z21.GR, Z); names = [str(n) for n in names]; ti = Z["ti"]; at = SF.row("2025-01-01"); k = np.where(ti >= at - 48)[0]; X = Z10.take(P, k).astype(np.float32); hi = ti[k].astype(np.int64); a20 = np.load(f"{SF.D}/a20_2026-12-22.npz"); Y = {h: np.clip(a20[f"y{h}"][k] / (Z["vol"][k] * h ** .5), -4, 4).astype(float) for h in (8, 12, 24)}; print("rows", X.shape, round(time.time() - t), "s", flush=True); R = {}
    for n, f, cols in (("with", sys.argv[1], None), ("without", sys.argv[2], A.plain(names))):
        F = L3.read(f); x = X if cols is None else X[:, cols]; assert len(F["names"]) == x.shape[1] and F["to"] == int(pd.Timestamp("2025-01-01").timestamp()); R[n] = L3.learning(F, x, hi, Y, at); R[n + ", as fitted"] = L3.learning(F, x, hi, {h: np.full(len(hi), np.nan) for h in Y}, at); print(n, "open interest", round(time.time() - t), "s", flush=True)
    d = SF.T0 + pd.to_timedelta(hi + 1, unit="h"); y4 = np.clip(Z["y4"][k] / (Z["vol"][k] * 2), -4, 4)
    for a in pd.date_range("2025-01-01", "2026-11-01", freq="2MS"):
        m = (d >= a) & (d < a + pd.Timedelta(days=60)); c = lambda p, q: np.corrcoef(R[p][m], R[q][m])[0, 1]; w = lambda p: Z10.worth(hi, R[p], Y[12], m & np.isfinite(Y[12])); print(f"{a:%Y-%m}: the two sets alike {c('with', 'without'):.3f} learning, {c('with, as fitted', 'without, as fitted'):.3f} as fitted | worth over 12 hours, learning: with {w('with'):.4f}, without {w('without'):.4f}; as fitted: {w('with, as fitted'):.4f}, {w('without, as fitted'):.4f}", flush=True)
    print(round(time.time() - t), "s")
