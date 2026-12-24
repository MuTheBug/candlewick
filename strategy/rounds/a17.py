# sixteenth search: the whole candidate, one function for the choosing years and the test. (1) a price on every dollar held (a3.py), (2) the cost a trade must bring back follows what forecasts were worth lately (a10.py), (3) models that learn as they go (a13.py, a15.py).
# usage: UNI=all a17.py learn | levels | [FIRST SET]
import sys, time
import numpy as np, pandas as pd, rounds.z33 as Z, rounds.z41 as T, rounds.a3 as A3, rounds.a10 as A10, rounds.a14 as A14, rounds.w21 as W21, engine2 as E2
LEVEL = {"Low": .5, "Medium": .75, "Normal": 1., "High": 1.5, "Max": 2.}
def level(k): return dict(target=.4 * k, mg=5 * k, wide=.25 * k, short=.05 * k)
def book(X, p, price=.02, root=.5, full=False, **kw):      # the positions, every hour, as shares of the account
    V = X
    if root: c = np.clip(A10.worth(X, p, 60., 12, 10.), .25, 1.5); V = {**X, "G": {**X["G"], "cost": X["G"]["cost"] / c[:, None] ** root}}
    return A3.trade(V, p, eta=price, full=full, **kw)
def _do(j):
    tag, f, kw = j; R = {}
    for k, X in Z._X.items():
        for n, r in Z.judge(X, book(X, A14._P[k][f], **kw)).items(): R.setdefault(n, []).append(r[0])
    return tag, {n: pd.concat(v) for n, v in R.items()}
def go(J, procs=3):
    from multiprocessing import get_context
    with get_context("fork").Pool(procs) as Q:
        for tag, R in Q.imap(_do, J):
            print(tag); [print(f"      {n:14s} " + " | ".join("%s %+.1f%% %.2f %.0f%%" % (y, *(v * s for v, s in zip(Z.stats(x), (100, 1, 100)))) for y, x in {**A14.years(d), "ALL": d["2022":]}.items()) + f" | worst day {d['2022':].min():.0%}, worst month {((1 + d['2022':]).resample('MS').prod() - 1).min():+.0%}", flush=True) for n, d in R.items()]
OLD = dict(price=0., root=0.)
if __name__ == "__main__":
    t = time.time(); what = sys.argv[1]; WAY = {"January's models as they are": ("0:4", "0", "0:4"), "January's models, learning": ("s1e-5:4", "au1e-4", "0:4"), "January's models, learning, the jumps too": ("s1e-5:4", "au1e-4", "s1e-5:4")}
    for k in (1, 2):
        X = Z._X[k] = Z.load(k); b = np.load(f"{Z.D}/a1_{k}.npz")["p"]; A14._P[k]["new models every month"] = b.astype(float)
        for n, w in WAY.items(): A14._P[k][n] = A14.mix(X, k, *w, b).astype(float)
    print("made", round(time.time() - t), "s", flush=True); names = ["new models every month"] + list(WAY)
    if what == "learn": go([(f"{n}; {o}", n, kw) for n in names for o, kw in (("0.25.0's optimiser", OLD), ("price and hurdle by worth", {}))])
    if what == "levels": go([(f"{l}: {n}; {o}", n, {**kw, **level(LEVEL[l])}) for l in ("Max",) for n, o, kw in ((names[0], "0.25.0's optimiser", OLD), (names[0], "price and hurdle by worth", {}), (names[2], "price and hurdle by worth", {}), (names[1], "0.25.0's optimiser", OLD))])
    print(round(time.time() - t), "s")
