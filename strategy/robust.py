"""Stress checks on train+2024 only (2025+ never loaded). usage: robust.py trials | caps | path"""
import sys, json, glob
from concurrent.futures import ProcessPoolExecutor
import numpy as np, pandas as pd
import search as Q, final as F
from engine import *; from signals import *
END = SPLITS["valid"][1]

def both(c):
    if Q.P is None: Q.init(END)
    W = Q.build(c)
    if W is None: return None
    x = simulate(Q.P, W, band=c["band"])["net"]; return score(x)
def score(x): return [stats(x[mask(Q.P, s)])["sharpe"] for s in ("train", "valid")]

def base(vt=0.2, **kw):
    P = prep(load(end=END))
    with ProcessPoolExecutor(4, initializer=Q.init, initargs=(END,)) as ex:
        Ws = list(ex.map(F._one, [(END, c) for c in F.cfgs()["top20"]]))
    return P, sum(Ws) / len(Ws)
def size(P, W, vt, mg, mw): return vol_target(P, W, simulate(P, W)["net"], vt, max_gross=mg, max_w=mw)
def show(P, W, tag, **k):
    o = []
    for sp in ("train", "valid"):
        s = simulate(P, W, band=.2, **k); m = mask(P, sp); st = stats(s["net"][m]); o.append(f"{sp}: SR {st['sharpe']:.2f} CAGR {st['cagr']:.0%} DD {st['mdd']:.0%} worst day {s['net'][m].min():.1%} gross {s['gross'][m].mean():.2f}")
    print(f"{tag:34s}", " | ".join(o), flush=True)

if __name__ == "__main__":
    mode = sys.argv[1]
    if mode == "trials":        # is train rank informative, and what does an average trial earn out of sample?
        R = [json.loads(l) for f in sorted(glob.glob(f"{D}/search_*.jsonl")) for l in open(f)]
        rng = np.random.default_rng(0); R = [R[i] for i in rng.choice(len(R), 300, replace=False)]
        for r in R: r["cfg"]["lbs"] = tuple(r["cfg"]["lbs"])
        with ProcessPoolExecutor(4, initializer=Q.init, initargs=(END,)) as ex: V = list(ex.map(both, [r["cfg"] for r in R], chunksize=8))
        a = np.array([[r["score"], *v] for r, v in zip(R, V)]); print("rank corr(train score, 2024 sharpe)", round(pd.DataFrame(a).corr("spearman").iloc[0, 2], 2))
        print("2024 sharpe quantiles 5/25/50/75/95 of random trials", np.quantile(a[:, 2], [.05, .25, .5, .75, .95]).round(2), "share>0", (a[:, 2] > 0).mean().round(2))
    if mode == "caps":
        P, W0 = base()
        W = size(P, W0, .2, 3, .25); m = mask(P, "valid"); print("abs weight max/99.9%/99%", np.abs(W).max().round(3), np.quantile(np.abs(W[W != 0]), [.999, .99]).round(3), "names held", (np.abs(W) > .002).sum(1)[m].mean().round(1))
        show(P, W, "base")
        X = np.zeros_like(W); X[1:] = W[:-1]; show(P, X, "one extra day late")
        show(P, W, "2x costs", cost_mult=2); show(P, W, "3x costs", cost_mult=3)
        s = simulate(P, W, band=.2); C = (s["W"] * (P["r"] - P["fund"]))
        for sp in ("train", "valid"):
            c = np.sort(C[mask(P, sp)].sum(0))[::-1]; print("  ", sp, "P&L share of best 5 / 10 coins", (c[:5].sum() / c.sum()).round(2), (c[:10].sum() / c.sum()).round(2), "worst coin", c[-1].round(3))
        for side, w in (("longs only", np.maximum(W, 0)), ("shorts only", np.minimum(W, 0))): show(P, w, side)
        for vt in (.2, .3, .4, .5):
            for mw in (.25, .10, .05): show(P, size(P, W0, vt, 3, mw), f"vol {vt} cap {mw}")
    if mode == "short":
        P, W0 = base()
        for vt in (.3, .4, .5):
            for ms in (.10, .06, .04, .03): show(P, vol_target(P, W0, simulate(P, W0)["net"], vt, max_gross=3, max_w=.25, max_short=ms), f"vol {vt} alt-short cap {ms}")
    if mode == "k":
        P = prep(load(end=END)); R = [json.loads(l) for f in sorted(glob.glob(f"{D}/search_*.jsonl")) for l in open(f)]
        for r in R: r["cfg"]["lbs"] = tuple(r["cfg"]["lbs"])
        R.sort(key=lambda r: -r["score"])
        with ProcessPoolExecutor(3, initializer=Q.init, initargs=(END,)) as ex: Ws = list(ex.map(F._one, [(END, r["cfg"]) for r in R[:100]], chunksize=4))
        for k in (1, 5, 10, 20, 50, 100):
            W0 = sum(Ws[:k]) / k; show(P, vol_target(P, W0, simulate(P, W0)["net"], .4, max_gross=3, max_w=.25, max_short=.04), f"top {k} vol .4 short cap .04")
