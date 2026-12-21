"""The frozen daily version at higher risk, limits fixed or growing with it. Not a selection: the numbers behind the app's risk levels."""
import numpy as np, engine as E, signals as S, live as V, bybit_search as B, roll, accounts as A
B.init(None); W0 = np.load(f"{E.D}/bybit_w0.npz")["W0"]
for v, sc in ((.2, 0), (.3, 0), (.4, 0), (.6, 0), (.5, 1), (.6, 1), (.8, 1), (1., 1)):
    W = roll.finish(B.L, W0, v, bool(sc), False); o = []
    for m in (1, 2):
        s = E.simulate(B.P, W, band=.2, cost_mult=m)
        for q in (("train", "valid", "holdout") if m == 1 else ("holdout",)): x = s["net"][E.mask(B.P, q)]; st = E.stats(x); o.append(f"{q}{' 2x costs' if m > 1 else ''} SR {st['sharpe']:.2f} {st['cagr']:.0%} DD {st['mdd']:.0%} worst {x.min():.1%}")
        if m == 1: y = B.P["dates"].year; h = E.mask(B.P, "holdout"); o.append("2025/2026 " + "/".join(f"{E.stats(s['net'][h & (y == k)])['cagr']:.0%}" for k in (2025, 2026)) + f" gross {np.abs(s['W'][h]).sum(1).mean():.1f} max {np.abs(s['W'][h]).sum(1).max():.1f}")
    print(f"vol {v} limits {'grow' if sc else 'fixed'}: " + " | ".join(o), flush=True)
