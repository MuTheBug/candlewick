# fourteenth search: what the new models earn on every coin over $1M a day, 2021-07..2023-12. usage: UNI=all z11.py look|coins|mix ...
import os, sys; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, limits as L, engine2 as E2, second_trade as ST, rounds.z1 as Z1
from rounds.z1 import A, B, D
def grab(names, pre="z10a"): return np.mean([np.load(f"{D}/{pre}_{B}_{n}.npy") for n in names], 0)
def start(): G = ST.grid(B); return G, ST.book(G), Z1.costs(G)
def old(G): z = np.load(f"{D}/s2_{B}_rows.npz", allow_pickle=True); return E2.onto(G, {k: z[k] for k in ("ti", "ci", "syms")}, .5 * grab(Z1.T_, "s2") + .5 * grab(Z1.N_, "s2"))      # the app 0.24.0's second engine: the 200 most traded over $3M
def soft(p, a):      # each coin's forecast mixed with its own of the decisions before: a of the new one
    o = p.copy(); last = np.full(p.shape[1], np.nan)
    for t in range(3, len(p), 4): x = p[t]; last = np.where(np.isfinite(x), np.where(np.isfinite(last), a * x + (1 - a) * last, x), np.nan); o[t] = last
    return o
U_ = {"100 > $10M": (100, 1e7, 3.), "> $5M, 5x": (400, 5e6, 5.), "> $3M, 5x": (400, 3e6, 5.), "> $2M, 5x": (400, 2e6, 5.), "> $1M, 5x": (400, 1e6, 5.)}
if __name__ == "__main__":
    what = sys.argv[1]; G, bk, P = start(); on = lambda v: E2.onto(G, Z1.rows(), v)
    if what == "look":      # z11.py look NAME[+NAME...] ...: the mean of the stored forecasts of each set
        us = [U_[k] for k in ("100 > $10M", "> $3M, 5x")]; J = [(f"{a[:34]:34s} {n}", lambda a=a, u=u: Z1.trade(G, bk, on(grab(a.split("+"))), Z1.universe(G, u[0], u[1]), mg=u[2])) for a in sys.argv[2:] for n, u in U_.items() if u in us]; Z1.go(G, P, J)
    if what == "coins":
        J = [(f"{a[:34]:34s} {n}", lambda a=a, u=u: Z1.trade(G, bk, on(grab(a.split("+"))), Z1.universe(G, u[0], u[1]), mg=u[2])) for a in sys.argv[2:] for n, u in U_.items()]; Z1.go(G, P, J)
    if what == "soft":      # z11.py soft SET ...
        J = [(f"{a[:30]:30s} new share {s:g} {n}", lambda a=a, u=U_[n], s=s, k=k: Z1.trade(G, bk, soft(on(grab(a.split("+"))), s), Z1.universe(G, u[0], u[1]), mg=u[2], kap=k)) for a in sys.argv[2:] for n in ("100 > $10M", "> $3M, 5x") for s, k in ((1., .7), (.7, .7), (.5, .7), (.3, .7), (.5, .4))]; Z1.go(G, P, J)
    if what == "final":      # z11.py final: the full set of models, refitted every quarter
        TY, TE = [f"q_y{h}" for h in (12, 24, 48)], [f"q_e{h}" for h in (12, 24, 48)]; NR, NP = [f"qraw_net{s}" for s in (0, 1)], [f"qplace_net{s}" for s in (0, 1)]; T, N = .5 * grab(TY) + .5 * grab(TE), .5 * grab(NR) + .5 * grab(NP); p1, o2 = Z1.first_engine(G), old(G)
        M = {"new trees": on(T), "new trees, y only": on(grab(TY)), "new trees, e only": on(grab(TE)), "new nets": on(N), "new, half trees half nets": on(.5 * T + .5 * N), "new, 2/3 trees": on(2 / 3 * T + 1 / 3 * N)}; best = M["new, half trees half nets"]; M["new and the first engine"] = np.where(np.isfinite(p1), 2 / 3 * best + 1 / 3 * p1, best); M["new and the old second engine"] = np.where(np.isfinite(o2), 2 / 3 * best + 1 / 3 * o2, best); tr = lambda p, u, **k: Z1.trade(G, bk, p, Z1.universe(G, u[0], u[1]), mg=k.pop("mg", u[2]), **k)
        J = [("the app 0.24.0", lambda: tr(Z1.both(p1, o2), U_["100 > $10M"]))] + [(f"{a} {n}", lambda p=p, u=U_[n]: tr(p, u)) for a, p in M.items() for n in ("100 > $10M", "> $3M, 5x")] + [(f"half and half {n}", lambda u=u: tr(best, u)) for n, u in U_.items() if n not in ("100 > $10M", "> $3M, 5x")] + [(f"half and half > $1M, {m:g}x", lambda m=m: tr(best, U_["> $1M, 5x"], mg=m)) for m in (3., 4., 7.)] + [(f"half and half > $1M, 5x, book {q:.0%}", lambda q=q: tr(best, U_["> $1M, 5x"], share=q)) for q in (0., .25, .35)]
        Z1.go(G, P, J)
    if what == "caps":      # z11.py caps SET: how much of the account one coin may be, sold short or bought
        p = on(grab(sys.argv[2].split("+"))); J = [(f"{n}: short up to {q:.1%}, long (small coins) {w:.0%}", lambda u=U_[n], q=q, w=w: Z1.trade(G, bk, p, Z1.universe(G, u[0], u[1]), mg=u[2], short=q, wide=w)) for n in ("> $3M, 5x", "> $1M, 5x") for q, w in ((.08, .25), (.05, .25), (.04, .25), (.03, .25), (.02, .25), (.05, .1), (.03, .1), (.03, .05))]; Z1.go(G, P, J)
