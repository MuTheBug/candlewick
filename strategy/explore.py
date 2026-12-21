"""Round 1: single-factor sweep on TRAIN only. Never prints anything after 2023."""
import sys, itertools
from concurrent.futures import ProcessPoolExecutor
import numpy as np, pandas as pd
from engine import *; from signals import *

P = None
def init():
    global P; P = prep(load(end=SPLITS["train"][1]))
def job(a):
    kind, n, kw = a; U = universe(P, n); m = mask(P, "train")
    if kind == "trend": W = trend(P, U, **kw)
    elif kind == "brk": W = breakout(P, U, **kw)
    else:
        kw = dict(kw); f = kw.pop("f", {}); W = xs(P, U, FACTORS[kind](P, **f), **kw)
    W = vol_target(P, W, simulate(P, W)["net"], 0.2)
    s = simulate(P, W); st = stats(s["net"][m]); y = P["dates"].year.values
    yr = [round(stats(s["net"][m & (y == k)])["sharpe"], 1) for k in range(2020, 2024)]
    g = (s["price"][m].mean() / max(s["net"][m].std(), 1e-9)) * 365 ** .5
    return dict(kind=kind, n=n, kw=str(kw) + (str(a[2].get("f", "")) if kind not in ("trend", "brk") else ""), sharpe=round(st["sharpe"], 2), gross_sr=round(g, 2), cagr=round(st["cagr"], 3), mdd=round(st["mdd"], 2), turn=round(s["turn"][m].mean(), 2), fund=round(s["fund"][m].mean() * 365, 3), cost=round(s["cost"][m].mean() * 365, 3), yrs=yr)

if __name__ == "__main__":
    J = []
    for n in (10, 30, 60):
        for lb in ((5, 10, 20), (10, 20, 40), (20, 40, 80), (10, 20, 40, 80), (40, 80, 160)):
            for sh in (0, .5, 1): J.append(("trend", n, dict(lbs=lb, short=sh)))
        for a, b in ((20, 10), (40, 20), (80, 40)):
            for sh in (0, 1): J.append(("brk", n, dict(n_in=a, n_out=b, short=sh)))
    G = dict(mom=[dict(L=l, skip=s) for l in (3, 7, 14, 30, 60, 120) for s in (0, 2)], carry=[dict(k=k) for k in (1, 3, 7, 14, 30)],
             rev=[dict(k=k) for k in (1, 2, 5)], lowvol=[dict(k=k) for k in (10, 30, 60)], max=[dict(k=k) for k in (10, 30)], age=[{}],
             volsurge=[dict(a=a, b=b) for a, b in ((3, 30), (5, 60), (20, 90))], taker=[dict(k=k) for k in (1, 5, 20)], hi=[dict(k=k) for k in (30, 90)], size=[{}])
    for f, L in G.items():
        for kw in L:
            for n in (40, 100):
                for sm in (1, 5): J.append((f, n, dict(f=kw, smooth=sm)))
    if len(sys.argv) > 1:                                   # batch 2
        J = []; G = dict(resmom=[dict(L=l) for l in (7, 14, 30, 60)], dcarry=[dict(a=1, b=14), dict(a=3, b=30), dict(a=7, b=60)], takerres=[dict(k=k) for k in (3, 5, 10, 20)],
            pvcorr=[dict(k=k) for k in (10, 20, 40)], skew=[dict(k=k) for k in (20, 60)], clv=[dict(k=k) for k in (5, 10, 20)], smooth=[dict(L=l) for l in (7, 14, 30, 60)],
            late=[dict(k=k) for k in (1, 5, 20)], illiq=[dict(k=20)], beta=[{}], season=[dict(w=w) for w in (4, 8)])
        J = [(f, n, dict(f=kw, smooth=sm)) for f, L in G.items() for kw in L for n in (40, 80) for sm in (1, 5)]
    with ProcessPoolExecutor(4, initializer=init) as ex: R = pd.DataFrame(ex.map(job, J, chunksize=2))
    R.to_csv(D + f"/round{len(sys.argv)}.csv", index=False); pd.set_option("display.width", 250, "display.max_rows", 500, "display.max_colwidth", 70)
    print(len(R), "trials"); print(R.sort_values("sharpe", ascending=False).groupby("kind").head(4).to_string(index=False))
