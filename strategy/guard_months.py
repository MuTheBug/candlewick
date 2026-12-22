"""What the app shows by month: every risk level with and without the short guard, as the app trades it (checked at each hourly close, closed at once at 2x the usual cost)."""
import json, numpy as np, pandas as pd, overlay as O, dev3 as D, trades as Tr
O.init(None); A, B = "2025-01-01", "2026-12-01"; ix = pd.date_range("2020-01-02", periods=len(O.G["P"]["dates"])); out = {}
for name, vt in (("Low", .2), ("Medium", .3), ("Normal", .4), ("High", .6), ("Max", .8)):
    W = D.fin(D.W0, vt)
    for g in (False, True):
        x = O.run(k=2., cut=g, delay=0, W=W, grow=max(1., vt / .4))[0]; r, y6 = Tr.rep(x, ix, A, B), Tr.rep(x, ix, "2026-01-01", B); s = pd.Series(x, ix)[A:"2026-11-30"]; m = (1 + s).groupby(s.index.strftime("%Y-%m")).prod() - 1
        print(f"{name:7s} {'guard' if g else 'now  '} avg month {r['month']:+.1%} | 2026 {y6['month']:+.1%} | won {r['won']:.0%} ({(m > 0).sum()}/{len(m)}) | best {m.max():+.1%} | worst {m.min():+.1%} | fall {r['dd']:.0%} | worst day {s.min():.1%}")
        out[f"{name}{'+guard' if g else ''}"] = [round(100 * v, 1) for v in m]
print(list(m.index)); print("Normal      ", out["Normal"]); print("Normal guard", out["Normal+guard"]); json.dump(out, open("data/guard_months.json", "w"))
