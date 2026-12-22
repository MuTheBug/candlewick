"""Seventh search, part A: how much more risk the short guard's smaller falls carry, at each hour the day can end.
usage: guard_risk.py OFFSET[+OFFSET..] ...  -> table, and data/guard_risk.npz per clock"""
import sys, numpy as np, pandas as pd, clocks as C, loop as K, trades as Tr, engine as E
SP = (("2020-07-01", "2025-01-01"), ("2025-01-01", "2026-12-01"), ("2026-01-01", "2026-12-01"))
def boot(x, n=4000, block=20, days=730, cut=0., seed=0):   # 24 months drawn in blocks; cut: this much of the average day's profit taken away first
    x = np.log1p(np.maximum(x - cut * x.mean(), -.95)); rg = np.random.default_rng(seed); T = len(x); s = rg.integers(0, T, (n, days // block + 1)); r = x[(s[:, :, None] + np.arange(block)) % T].reshape(n, -1)[:, :days]
    e = np.cumsum(r, 1); dd = 1 - np.exp((e - np.maximum(np.maximum.accumulate(e, 1), 0)).min(1)); return dd, np.exp(e[:, -1])
if __name__ == "__main__":
    C.init(); out = {}
    for a in sys.argv[1:]:
        o = tuple(int(v) for v in a.split("+"))
        for mult in (1., 2.):
            for tag, k, sc in (("Normal, no guard", 0., 1.), ("Normal + guard", 2., 1.), ("High + guard", 2., 1.5), ("Max + guard", 2., 2.), ("High, no guard", 0., 1.5)):
                if mult == 2. and tag[:3] in ("Max",): continue
                x = K.held(C.run(o, 0, k, delay=0, scale=sc, mult=mult)[0]); w = []
                for s in SP: r = Tr.rep(x.values, x.index, *s); w.append(f"{r['month']:+.1%} worst {r['worst']:+.0%} fall {r['dd']:.0%}")
                y = x["2025-01-01":"2026-11-30"]; z = "" 
                if mult == 1.:
                    out[f"{a}|{tag}"] = x.values; p = x["2020-07-01":"2026-11-30"].values; d1, e1 = boot(p); d2, e2 = boot(p, cut=.5); z = f" | 2 years at random: fall median {np.median(d1):.0%}, 1 in 20 {np.quantile(d1, .95):.0%}; half the profit: {np.median(d2):.0%}, {np.quantile(d2, .95):.0%}, loses money {np.mean(e2 < 1):.0%}"
                print(f"day ends {a:8s} costs x{mult:.0f} {tag:17s} " + " | ".join(f"{s[0][2:4]}-{int(s[1][2:4]) - (s[1][5:7] == '01')}: {t}" for s, t in zip(SP, w)) + f" | worst day {y.min():.1%}{z}", flush=True)
    np.savez(f"{E.D}/guard_risk_{'_'.join(sys.argv[1:])}.npz", **out)
