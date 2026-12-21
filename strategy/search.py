"""Round 2: random search over a composite long/short book + trend sleeve. TRAIN rows only are ever loaded.
usage: search.py SEED N"""
import sys, json, time
from concurrent.futures import ProcessPoolExecutor
import numpy as np, pandas as pd
from engine import *; from signals import *

GRID = dict(n=[30, 40, 60, 80, 100], q=[0.0, 0.2, 0.4, 0.6], smooth=[1, 3, 5, 10], min_age=[30, 60, 120],
            w_carry=[0, .5, 1, 2], k_carry=[1, 3, 7, 14, 30], w_taker=[0, .5, 1, 2], k_taker=[3, 5, 10, 20], w_mom=[0, .5, 1], L_mom=[7, 14, 30, 60],
            w_hi=[0, .5, 1], k_hi=[30, 60, 90], w_lowvol=[0, .5, 1], k_lowvol=[20, 60], neutral=["beta", "dollar"],
            a_trend=[0, .25, .5, .75, 1], n_trend=[10, 20, 30, 60], lbs=[(10, 20, 40), (20, 40, 80), (10, 20, 40, 80)], short=[0, .5, 1], band=[0, .2, .4])
P, C = None, {}
def init(end):
    global P; P = prep(load(end=end)); C.clear()
def memo(k, f):
    if k not in C:
        if len(C) > 150: C.pop(next(iter(C)))
        C[k] = f()
    return C[k]

def build(c, vt=0.2, max_gross=3.0, P_=None):
    p = P_ or P; mm = memo if P_ is None else (lambda k, f: f())
    U = mm(("U", c["n"], c["min_age"]), lambda: universe(p, c["n"], c["min_age"]))
    Z = 0
    for f, a in (("carry", ("k", "k_carry")), ("taker", ("k", "k_taker")), ("mom", ("L", "L_mom")), ("hi", ("k", "k_hi")), ("lowvol", ("k", "k_lowvol"))):
        if c["w_" + f]: Z = Z + c["w_" + f] * mm((f, c[a[1]], c["n"], c["min_age"]), lambda: zrank(FACTORS[f](p, **{a[0]: c[a[1]]}), U).fillna(0).where(U))
    W = 0
    if not isinstance(Z, int):
        X = xs(p, U, Z, c["q"], c["smooth"], c["neutral"]); W = W + vol_target(p, X, simulate(p, X)["net"], 0.2, max_gross=10, max_w=1)
    if c["a_trend"]:
        def tr():
            u = universe(p, c["n_trend"], 60); X = trend(p, u, c["lbs"], c["short"]); return vol_target(p, X, simulate(p, X)["net"], 0.2, max_gross=10, max_w=1)
        W = W + c["a_trend"] * mm(("tr", c["n_trend"], c["lbs"], c["short"]), tr)
    if isinstance(W, int): return None
    return vol_target(p, W, simulate(p, W)["net"], vt, max_gross=max_gross)

def score(x, dates):
    y = dates.year.values; s = np.array([stats(x[y == k])["sharpe"] for k in np.unique(y)]); return np.minimum(s, 3).mean() - 0.5 * np.minimum(s, 3).std(), s
def trial(c):
    W = build(c)
    if W is None: return None
    m = mask(P, "train"); s = simulate(P, W, band=c["band"]); x = s["net"][m]; sc, yr = score(x, P["dates"][m]); st = stats(x)
    return dict(score=sc, **st, turn=s["turn"][m].mean(), gross=s["gross"][m].mean(), yrs=[round(v, 1) for v in yr], cfg=c)

if __name__ == "__main__":
    seed, N = int(sys.argv[1]), int(sys.argv[2]); rng = np.random.default_rng(seed); t0 = time.time()
    J = [{k: v[rng.integers(len(v))] for k, v in GRID.items()} for _ in range(N)]
    J.sort(key=lambda c: (c["n"], c["min_age"], c["n_trend"], c["k_carry"]))
    with ProcessPoolExecutor(4, initializer=init, initargs=(SPLITS["train"][1],)) as ex: R = [r for r in ex.map(trial, J, chunksize=max(1, N // 40)) if r]
    R.sort(key=lambda r: -r["score"])
    with open(f"{D}/search_{seed}.jsonl", "w") as f: f.writelines(json.dumps(r, default=float) + "\n" for r in R)
    print(len(R), "trials", round(time.time() - t0), "s; median sharpe", round(np.median([r["sharpe"] for r in R]), 2))
    for r in R[:12]: print({k: round(v, 2) for k, v in r.items() if isinstance(v, float)}, r["yrs"], {k: v for k, v in r["cfg"].items()})
