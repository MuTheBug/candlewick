# eighth search, second batch, the choosing: on the old years (DATA=data/old0) or on data to 2024; nothing later is printed.   usage: t9.py [idea ...]
import sys, numpy as np, pandas as pd, old as O, newdata2 as N, engine as E
if __name__ == "__main__":
    W0 = np.load(f"{E.D}/bybit_w0.npz")["W0"]; O.init(W0); names = sys.argv[1:] or (N.OLDIDEAS if O.OLD else N.LATER); a, b = (O.A0, "2020-06-30") if O.OLD else ("2020-07-01", "2024-12-31"); bk = O.held(E.simulate(O.D.P, O.fin(W0), band=.2)["net"]); X = N.scores(names); U = np.asarray(O.S.universe(O.D.L, 60)); Y = pd.DatetimeIndex(O.D.P["dates"]).year
    for k in names:
        w = N.sleeve(k, X.get(k)); g, c = (O.held(E.simulate(O.D.P, w, band=.2, cost_mult=m)["net"])[a:b] for m in (0., 1.)); on = O.held(np.abs(w).sum(1))[a:b] > 0
        if on.sum() < 200: print(f"{k:26s} too little data: {int(on.sum())} days"); continue
        f = on.index[on.values.argmax()]; g, c = g[f:], c[f:]; cov = {int(y): round(float((np.isfinite(X[k]) & U)[Y == y].sum(1).mean())) for y in np.unique(Y) if y <= pd.Timestamp(b).year} if k in X else ""; per = [g[u:v] for u, v in ((O.A0, "2019-03-31"), (O.A1, "2020-06-30"))] if O.OLD else [g[str(y)] for y in range(f.year, 2025)]; per = [O.sr(q) for q in per if len(q) >= 90]; same = sum(np.sign(v) == np.sign(O.sr(g)) for v in per) / len(per); p = abs(O.sr(g)) >= (.6 if O.OLD else 1.) and same >= (1. if O.OLD else .75)
        print(f"{k:26s} from {str(f)[:10]}: before costs {O.sr(g):+.2f} ({'halves' if O.OLD else 'years'} {' '.join(f'{v:+.1f}' for v in per)}) | after costs {O.sr(c):+.2f}, turned around {O.sr(2 * -g + c):+.2f} | with the book {np.corrcoef(c, bk[c.index])[0, 1]:+.2f} | coins {cov} | {'PASS' + (' turned around' if O.sr(g) < 0 else '') if p else 'fail'}", flush=True)
    if O.OLD or "run" in names:
        x = pd.Series(E.simulate(O.D.P, O.fin(W0), band=.2)["net"]); s = np.where(x.rolling(60, min_periods=30).sum().shift(2) > 0, 1.25, .75); y = E.simulate(O.D.P, O.fin(W0) * s[:, None], band=.2)["net"]; O.line("the book", x.values); O.line("the book sized by its own last 60 days", y)
