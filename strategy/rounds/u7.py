# ninth search: the one test, 2017-12..2020-06 and 2024-01..2026-11 (66 months). First `DATA=data/old0 u7.py old`, then `u7.py new`, then `u7.py both`
import sys, numpy as np, pandas as pd, old as O, engine as E, sleeves as Sl, split as Sp, trades as Tr, loop as K
from rounds.t5 import F, sim, vt
A = {"candidate": dict(hl=3., q=.5, n=3), "neighbour: sleeves at full size": dict(hl=3., q=1., n=3), "neighbour: record of 1 year": dict(hl=1., q=.5, n=3), "neighbour: sleeves at a quarter": dict(hl=3., q=.25, n=3), "neighbour: no slowing": dict(hl=3., q=.5, n=1)}
OLD, Y24, NEW = ("2017-12-01", "2020-07-01"), ("2024-01-01", "2025-01-01"), ("2025-01-01", "2026-12-01"); HERE = Sp.HERE
def run(which):
    Sl.start("all"); z, X = Sl.load("all"); nm = list(z["names"]); m = vt(O.D.W0, .2); b = sim(F(m)); d = pd.date_range(O.FIRST + pd.Timedelta(days=1), periods=len(b)); al = Sp.aliver("all")
    if which == "old": H = pd.DataFrame(z["net"], d, nm); H = H.where((H != 0).cummax()); h, st = pd.Series(b, d), "2017-10-01"
    else: H, _ = Sp.history("all"); H = H["2017-08-19":]; o = np.load(f"{HERE}/data/old0/core_ret.npy"); h, st = pd.concat([pd.Series(o, pd.date_range("2017-08-19", periods=len(o)))[:"2020-06-30"], O.held(b)["2020-07-01":]]), "2020-07-01"
    R = {("book", 1): b, ("book", 2): sim(F(m), 2.)}; WS = {}
    for hl in (3., 1.): WS[hl] = Sp.beyond(H, h, al, hl, start=st)
    for k, a in A.items(): s = Sp.slow(Sp.total(X, nm, WS[a["hl"]]), a["n"]); W = F(m + a["q"] * s); R[k, 1], R[k, 2] = sim(W), sim(W, 2.); R[k, 0] = np.abs(W).sum(1)
    s = Sp.slow(Sp.total(X, nm, WS[3.]), 3); R["sleeves alone", 1], R["sleeves alone", 2] = sim(F(s)), sim(F(s), 2.); WS[3.].to_pickle(f"{HERE}/data/u7_weights_{which}.pkl"); pd.DataFrame({f"{k}|{c}": v for (k, c), v in R.items()}, d).to_pickle(f"{HERE}/data/u7_{which}.pkl")
def at(x, fall):      # average month of blocks x (list of series) if sized so that the worst fall over them, one after the other, is `fall`
    y = pd.concat(x).values; mo = pd.concat([pd.Series(q.index.strftime("%Y-%m")) for q in x]).nunique(); f = lambda k: (lambda e: ((e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min(), e[-1]))(np.cumprod(1 + np.maximum(y * k, -.95))); lo, hi = .05, 6.
    for _ in range(40): c = (lo + hi) / 2; lo, hi = (c, hi) if -f(c)[0] < fall else (lo, c)
    return f(lo)[1] ** (1 / mo) - 1
def both():
    o, n = pd.read_pickle(f"{HERE}/data/u7_old.pkl"), pd.read_pickle(f"{HERE}/data/u7_new.pkl"); cut = lambda q, s: q[s[0]:s[1]][:-1] if s[1] in q.index.strftime("%Y-%m-%d") else q[s[0]:s[1]]; B = {"2017-12..2020-06": (o, OLD), "2024": (n, Y24), "2025-01..2026-11": (n, NEW)}; fall = {}
    for c in (1, 2):
        print(f"== costs x{c}: each block, then all 66 months")
        for k in ("book", "candidate") + ((tuple(list(A)[1:]) + ("sleeves alone",)) if c == 1 else ()):
            L, T = [], []
            for t, (q, s) in B.items(): x = cut(q[f"{k}|{c}"], s); T.append(x); r = Tr.rep(x.values, x.index, *s); fall[t, c] = -r["dd"] if k == "book" else fall[t, c]; L.append(f"{Tr.fmt(r)}, same fall {at([x], fall[t, c]):+.1%}")
            y = pd.concat(T); e = np.cumprod(1 + y.values); dd = (e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min(); fall["all", c] = -dd if k == "book" else fall["all", c]; print(f"{k:32s} " + " | ".join(L) + f" || ALL {e[-1] ** (1 / 66) - 1:+.1%}/mo fall {dd:.0%} SR {O.sr(y):.2f}, same fall {at(T, fall['all', c]):+.1%}/mo")
            if k == "book": base = y
            elif c == 1 or k == "candidate":
                u = lambda q: q.values / q.std(); g = u(y) - u(base); rg = np.random.default_rng(0); N = len(g); s = rg.integers(0, N, (5000, N // 20 + 1)); bt = g[((s[:, :, None] + np.arange(20)) % N).reshape(5000, -1)[:, :N]].mean(1); print(f"{'':32s} gain in Sharpe over the 66 months {g.mean() * 365 ** .5:+.2f}, luck p {np.mean(bt - g.mean() >= g.mean()):.3f}; correlation with the book {np.corrcoef(y, base)[0, 1]:.2f}")
if __name__ == "__main__": both() if sys.argv[1] == "both" else run(sys.argv[1])
