# sixteenth search, for the app: the numbers it shows from 0.26.0 on. Models that are never replaced and learn as they go, by the app's own rule (learn3.py learning): those of January 2025 used until November 2026; at every level of risk, month by month, and with small accounts. No new choice: the same candidate as in a19.py.
# usage: UNI=all DATA=data/new END=2026-12-22 a22.py [MONEY ...]      (first: a13.py trees 2025-2026 qm|qn 8|12 cn1e-5:4, nets 2025-2026 cau1e-4)
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, engine2 as E2, rounds.w21 as T, rounds.z33 as Z, rounds.z36 as Y, rounds.z41 as Z41, rounds.z63 as Z63, rounds.a19 as A19
APP = dict(trees="cn1e-5:4", nets="cau1e-4", jump="0:4"); A, B = "2025-01-01", "2026-11-30"
def say(n, d): x = d[A:B]; M = ((1 + x).groupby(x.index.strftime("%Y-%m")).prod() - 1) * 100; print(f"{n:34s} {T.month(x):+.1%} a month (2026: {T.month(x['2026-01-01':]):+.1%}), Sharpe {x.mean() / x.std() * 365 ** .5:.2f}, months won {(M > 0).sum()} of {len(M)}, worst {M.min():+.1f}%, fall {-T.fall(x):.0%}, worst day {x.min():.0%} | " + " ".join(f"{v:.1f}" for v in M), flush=True)
if __name__ == "__main__":
    t = time.time(); X = Z.load(3); G = X["G"]; fresh = Z.forecast(X, Z41.FROZEN["mix"]); P = {"new models every month": fresh, "one set of models, learning": A19.forecast(X, A19.AGES[1], APP, False, fresh)}; S = Z41.FROZEN["set"]
    for n, p in P.items():
        for l, k in (("Low", .5), ("Medium", .75), ("Normal", 1.), ("High", 1.5), ("Max", 2.)):
            W = Y.trade(X, p, **{**S, "target": .4 * k, "mg": 5 * k, "wide": .25 * k, "short": .05 * k})
            for r, (cb, cs) in X["P"].items():
                if r == "limit" or l == "Normal": net, _, _ = Z41.held(G, W, cb, cs); say(f"{n[:3]} {l}{'' if r == 'limit' else ', 2 bps through'}", E2.day(G, net, X["A"], X["B"]))
            if l == "Normal":
                for m in map(float, sys.argv[1:]): d, held, num, off = Z63.small(G, np.nan_to_num(W), *X["P"]["limit"], m, "2025-01-01", "2026-12-01", "both"); say(f"{n[:3]} ${m:,.0f} ({held:.0f} coins)", d)
        print(round(time.time() - t), "s", flush=True)
