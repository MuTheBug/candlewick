# nineteenth search (PROTOCOL19.md), after its tests and for information only: UNI=small DATA=data/new END=2026-12-22 e8.py
# how much of the $200 result is luck in the rounding? the same for the sizes around it; and what a start at a day drawn at random would have seen
import sys, numpy as np, pandas as pd; sys.argv = ["x"]
import os; os.environ.setdefault("UNI", "small"); os.environ.setdefault("DATA", "data/new"); import rounds.e6 as E, rounds.c2 as C, rounds.d1 as D1
E._X, p = C.load(("1",)); w = lambda eta, risk=1.: E.weights(E._X, p["1"], 1.5e6, 2., eta, risk); E._W = {"app": w(0.), "new": w(.02), "more": w(.02, 1.5)}; S = (180., 220., 250., 300., 350., 400.)
O = E.go([(n, n, 2., m, {} if n == "app" else dict(even=.5), "limit") for m in S for n in ("app", "new", "more")]); T3 = pd.read_pickle("data/e6_T3.pkl"); O.update({k: v for k, v in T3.items() if k[1] == 200. and k[2] == "limit"}); pd.to_pickle(O, "data/e8.pkl"); A = (180., 200.) + S[1:]
for n in ("app", "new", "more"):
    L = [O[n, m, "limit"][0][:E.LAST] for m in A]; f = lambda a, b: np.exp(np.mean([np.log1p(D1.month(x[a:b])) for x in L])) - 1; print(n, f"{len(A)} accounts from $180 to $400: {f('2025', E.LAST):+.1%} a month (each: " + " ".join(f"{D1.month(x):.0%}" for x in L) + "), " + ", ".join(f"{q} {f(a, b):+.1%}" for q, a, b in E.PARTS_OF_TIME) + f"; worst fall {np.mean([D1.fall(x) for x in L]):.0%} on average, {min(D1.fall(x) for x in L):.0%} at worst")
for a in ("2025-01-01", "2026-06-01"):
    for n in ("app", "new", "more"):
        o = []
        for h in (30, 91):
            Z = np.concatenate([(lambda c: np.stack([c[h:] / c[:-h], pd.Series(c)[::-1].rolling(h + 1).min()[::-1].values[:-h] / c[:-h]]))(np.r_[1., (1 + O[n, m, "limit"][0][a:]).cumprod().values]) for m in A], 1); o.append(f"{h} days: middle ${200 * np.median(Z[0]):.0f}, worst tenth ${200 * np.quantile(Z[0], .1):.0f}, below $200 {np.mean(Z[0] < 1):.0%}, on the way below $140 {np.mean(Z[1] < .7):.0%}, below $100 {np.mean(Z[1] < .5):.0%}")
        print(f"starts from {a} on, $200, {n}: " + " | ".join(o))
