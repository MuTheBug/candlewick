# fifteenth search: trading with the order book's forecast on top of the mix. 2023-04..2023-12 and 2024 (the book starts in 2023). usage: UNI=all z57.py NAME_H*C ...  (files data/z55_<NAME>_<H>.npz)
import sys, time
import numpy as np, pandas as pd, rounds.z33 as Z, rounds.z36 as Y, rounds.z51 as S, rounds.z54 as W
_A = {}
def added(k, f, h):
    if (k, f) not in _A: z = np.load(f"{W.D}/z54_{k}.npz"); p = np.load(f"{W.D}/z55_{f}.npz")["ab"[k - 1]]; o = np.zeros(Z._X[k]["G"]["pf"].shape); w = np.isfinite(p); o[z["t"][w], z["i"][w]] = p[w] * (24 / h) ** .5; _A[k, f] = o
    return _A[k, f]
def do(j):
    tag, spec, kw = j; R = []
    for k, X in Z._X.items():
        p = Y.F[k][S.B]
        for x in spec: f, c = x.split("*"); p = p + float(c) * added(k, f, int(f.split("_")[-1]))
        r = Z.judge(X, Y.trade(X, p, **{**S.A, **kw})); a = "2023-04-01" if k == 1 else "2024-01-01"; R.append({n: (v[0][a:], v[1][pd.Timestamp(a) <= X["G"]["t"]] if False else v[1], v[2]) for n, v in r.items()})
    return tag, R
def show(tag, R):
    o = []
    for n in R[0]: o.append(f"{n}: " + " | ".join("%s %+.1f%% %.2f %.0f%% %+.0f%%" % (y, *(v * s for v, s in zip(Z.stats(r[n][0]), (100, 1, 100, 100)))) for y, r in zip(("2023-04..12", "2024"), R)))
    print(f"{tag[:60]:60s} " + " || ".join(o) + " || " + ", ".join(f"{np.abs(r['limit'][2]).sum() / len(r['limit'][0]):.1f}" if False else "" for r in R), flush=True)
def go(J, procs=3):
    from multiprocessing import get_context
    for k in (1, 2): Z._X[k] = Z.load(k); Y.F[k] = {}
    Y.add(S.B)
    for _, spec, _ in J:
        for x in spec: f = x.split("*")[0]; [added(k, f, int(f.split("_")[-1])) for k in (1, 2)]
    with get_context("fork").Pool(procs) as P: [show(*r) for r in P.imap(do, J)]
if __name__ == "__main__":
    t = time.time(); go([("mix", [], {})] + [(x, x.split("+"), {}) for x in sys.argv[1:]]); print(round(time.time() - t), "s")
