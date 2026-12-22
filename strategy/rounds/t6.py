# eighth search, D: signals from new data, each alone at 20% volatility. `choose` shows nothing after 2024
import numpy as np, pandas as pd, old as O, newdata as N, engine as E
if __name__ == "__main__":
    O.init(np.load(f"{E.D}/bybit_w0.npz")["W0"]); R, info = N.sleeves(); np.savez_compressed(f"{E.D}/newdata.npz", **R); y = pd.DatetimeIndex(O.D.P["dates"]).year; print("coins with data, mean by year:", {k: {int(q): round(float(v[y == q].mean()), 1) for q in range(2020, 2027)} for k, v in info.items()}); bk = O.held(E.simulate(O.D.P, O.fin(O.D.W0), band=.2)["net"])[:"2024-12-31"]; ok = []
    for k, w in R.items():
        g, c = (O.held(E.simulate(O.D.P, w, band=.2, cost_mult=q)["net"])["2020-07-01":"2024-12-31"] for q in (0., 1.)); on = O.held(np.abs(w).sum(1))["2020-07-01":"2024-12-31"] > 0; first = on.index[on.values.argmax()]; g, c = g[first:], c[first:]; yr = {q: O.sr(g[str(q)]) for q in range(first.year, 2025) if (g.index.year == q).sum() >= 90}; p = O.sr(g) >= .6 and sum(v > 0 for v in yr.values()) >= 2 / 3 * len(yr); ok += [k] * int(p)
        print(f"{k:22s} from {str(first)[:10]} to 2024: before costs {O.sr(g):+.2f} (by year {' '.join(f'{v:+.1f}' for v in yr.values())}) | after costs {O.sr(c):+.2f} | correlation with the book {np.corrcoef(c, bk[first:])[0, 1]:+.2f} | {'PASS' if p else 'fail'}", flush=True)
    print("passed:", ok)
