# twentieth search: the rule with the app's kind of models: those of each January, learning as they go (2022, 2023, 2024). Is what is usual for them what is usual for new models every month, and does the rule rest as long as the longs earn?
# usage: UNI=all g4.py 1 | g4.py 2
import os, sys, time; os.environ.setdefault("UNI", "all"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, rounds.z33 as Z, rounds.g1 as G1, rounds.g2 as G2, rounds.a14 as A14, rounds.a22 as A22, rounds.a3 as A3, limits as L, engine2 as E2
def learning(X, fresh, years, way=A22.APP):      # as a19.forecast, for the years there are
    o = np.array(fresh, float); yr = pd.DatetimeIndex(X["G"]["t"]).year.values
    def part(n, w, on, scale=1.):
        q = np.full(o.shape, np.nan, np.float32)
        for h in range(4): ti, ci = A14.where(X, h); at, p = A14.piece(0, h, n, on, w); m = np.isfinite(p) & (ci[at] >= 0); q[ti[at[m]], ci[at[m]]] = p[m] * scale
        return q
    for y in years:
        k = yr == y
        if k.any(): p = .5 * np.mean([part(n, way["trees"], str(y), (24 / h) ** .5) for n, h in A14.TREES], 0) + .5 * part("nets", way["nets"], str(y)) + part("qj24", way["jump"], str(y)); o[k] = p[k]
    return o
if __name__ == "__main__":
    t0 = time.time(); k = int(ARGS[0]); X = Z.load(k); G = X["G"]; p = np.load(f"{Z.D}/a1_{k}.npz")["p"].astype(float); Y = {1: (2022, 2023), 2: (2024,)}[k]; f = learning(X, p, Y); T = pd.DatetimeIndex(G["t"]); s = np.isin(T.year, Y); print("likeness of the forecasts to the monthly ones", round(np.corrcoef(p[s][np.isfinite(p[s]) & np.isfinite(f[s])], f[s][np.isfinite(p[s]) & np.isfinite(f[s])])[0, 1], 3))
    for n, q in (("new models every month", p), ("models of each January that learn", f)):
        t, o = G1.sides(G, q); d = pd.DataFrame(np.nan_to_num(o), t, columns=["Le", "Lp", "Se", "Sp"]); d = d[d.index.year.isin(Y)]; M = d.resample("MS").sum(); print(n, "| came true: longs", round(d.Le.sum() / d.Lp.sum(), 2), "shorts", round(d.Se.sum() / d.Sp.sum(), 2), "| promised a day", round(d.Lp.mean(), 3), round(d.Sp.mean(), 3), "| longs by month", " ".join(f"{v:.2f}" for v in M.Le / M.Lp))
        for name, r in (("60 days, half-life 30, under .6", dict(hl=30, n0=0, tilt=True, dead=.6, win=60)),):
            K = G2.trust(G, q, **r); v = pd.Series(K[0], T); v = v[v.index.year.isin(Y)]; print(f"   {name}: trust in the longs by month", " ".join(f"{x:.2f}" for x in v.resample("MS").mean())); a, b = f"{Y[0]}-01-01", f"{Y[-1]}-12-31"
            for what, x in (("without", q), ("with", G2.apply(G, q, K))): net = L.run(G, np.nan_to_num(A3.trade(X, x, **{**G2.SET, **G2.MAX})), *X["P"]["limit"], .2, 1)[0]; e = E2.day(G, net, X["A"], X["B"])[a:b]; print(f"      {what:7s} {G2.month(e):+.1%} a month, Sharpe {e.mean() / e.std() * 365 ** .5:.2f}, worst fall {-G2.T.fall(e):.0%}")
    print(round(time.time() - t0), "s")
