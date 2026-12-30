# twenty-third search (PROTOCOL23.md): the same books in accounts of $200 and $5,000 (Bybit's smallest order of 5 USDT, positions as rounds/d1.py), 2022-01..2023-12 and 2024.
# usage: [KW=kap=1.1] KIND=app|every|all|both|two UNI=all [DATA=data/new END=2026-12-22 ONLY=2] k11.py MARK:FIRST (the settings of rounds/k2.py; -> /dev/shm/k1/small_K_MARK_FIRST_KIND_KW.pkl) | k11.py read NAME ... (the first is the yardstick)
import os, sys, time; os.environ.setdefault("UNI", "all"); os.environ.setdefault("KIND", "app"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd
OUT = "/dev/shm/k1"; MONEY = (200., 5000.); COSTS = ("limit", "2 bps through"); SPAN = {1: ("2022-01-01", "2024-01-01"), 2: ("2024-01-01", "2025-01-01")}
def one(j):
    m, c = j; h, n, g = D1.small(X, W, 2., m, *SPAN[k], costs=c, **(dict(even=.5) if m <= 500 else {})); return j, (D1.days(h), n, g.mean())
if __name__ == "__main__":
    t0 = time.time()
    if ARGS[0] == "read":
        import rounds.g2 as G2, rounds.d1 as D1
        R = {n: {k: pd.read_pickle(f) for k in (1, 2) if os.path.exists(f := f"{OUT}/small_{k}_{n}.pkl")} for n in ARGS[1:]}; norm = lambda d: d.set_axis(d.index.normalize())
        for m in MONEY:
            for c in COSTS:
                print(f"${m:,.0f}, {c}")
                for n, r in R.items():
                    o = []
                    for k, y in ((1, "2022"), (1, "2023"), (2, "2024")):
                        if k not in r: o.append("-"); continue
                        d, q, g = r[k][m, c]; d = norm(d)[y]; b = norm(R[ARGS[1]][k][m, c][0])[y]; o.append(f"{D1.month(d):+.1%} {D1.sharpe(d):.2f} {D1.fall(d):.0%} ({q[2]:.1f}x a day{'' if n == ARGS[1] else ', p %.3f' % G2.T.luck(d, b)[1]})")
                    print(f"   {n:28s} " + " | ".join(o), flush=True)
        sys.exit()
    import rounds.k2 as K2, rounds.d1 as D1; from multiprocessing import get_context
    k = int(os.environ.get("ONLY", "1")); X0 = K2.Z.load(k)
    for v in ARGS:
        mark, first = (int(x) for x in v.split(":")); X = K2.moved(X0, k, mark, first); p = K2.whole(k) if mark == 0 else K2.said(X, mark); W = np.nan_to_num(K2.A3.trade(X, p, **{**K2.G2.SET, **K2.G2.MAX, **K2.KW})).astype(np.float32); del p
        with get_context("fork").Pool(2) as Q: O = dict(Q.imap_unordered(one, [(m, c) for m in MONEY for c in COSTS]))
        pd.to_pickle(O, f"{OUT}/small_{k}_{mark}_{first}_{K2.KIND}{K2.TAG}.pkl"); print(v, K2.KIND, K2.TAG, round(time.time() - t0), "s", flush=True)
