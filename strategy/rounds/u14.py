# ninth search, second approach: is "herd" a flat hill or a lucky peak? Other windows, coin counts, slopes, on all four periods. `u14.py run` on each data set, then `u14.py show`
import sys, numpy as np, pandas as pd, old as O, sleeves as Sl
from rounds.t5 import sim
from rounds.u12 import B, HERE, at
def herd(n=20, coins=60, rank=365, way="square"):
    P, L = O.D.P, O.D.L; ok = np.isfinite(P["exec"]) & P["crypto"][None] & (P["age"] >= 30) & (P["adv"] >= 1e7) & np.isfinite(P["close"]); a = pd.DataFrame(np.where(ok, P["adv"], np.nan)); U = (a.rank(axis=1, ascending=False) <= coins).values; z = (L["ret"] / L["vol"].shift(1)).clip(-5, 5).where(U)
    if way == "square": h = (z.mean(axis=1) ** 2).rolling(n).mean() / (z ** 2).mean(axis=1).rolling(n).mean()
    else: h = (z.sub(z.mean(axis=1), axis=0) ** 2).mean(axis=1).rolling(n).mean() * -1      # only how far the coins lie apart, day by day
    return h.replace([np.inf, -np.inf], np.nan).rolling(rank, min_periods=90).rank(pct=True).fillna(.5).values
V = {"20 days, 1.5 - rank (as written)": ({}, 1.), "20 days, 1.75 - 1.5 rank": ({}, 1.5), "20 days, 2 - 2 rank": ({}, 2.)}
V |= {f"{n} days": (dict(n=n), 1.) for n in (5, 10, 40, 60)} | {f"{c} coins": (dict(coins=c), 1.) for c in (20, 40, 100)} | {f"rank in {r} days": (dict(rank=r), 1.) for r in (180, 730)} | {"distance only": (dict(way="distance"), 1.)}
def run():
    Sl.start("all"); W = O.fin(O.D.W0); d = pd.date_range(O.FIRST + pd.Timedelta(days=1), periods=len(W)); R = {("book", c): pd.Series(sim(W, c), d) for c in (1., 2.)}
    for t, (k, s) in V.items():
        h = herd(**k); w = W * (1 + s * (.5 - h))[:, None]; w *= np.minimum(1, 3 / np.maximum(np.abs(w).sum(1, keepdims=True), 1e-9))
        for c in (1., 2.): R[t, c] = pd.Series(sim(w, c), d)
    pd.to_pickle(R, f"{HERE}/data/u14_{'old' if O.OLD else 'new'}.pkl")
def show():
    R = [pd.read_pickle(f"{HERE}/data/u14_{k}.pkl") for k in ("old", "new")]
    for c in (1., 2.):
        P = {k: [R[0 if i == 0 else 1][k, c][a:b] for i, (a, b) in enumerate(B)] for k in ["book"] + list(V)}; fall = [-(lambda e: (e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min())(np.cumprod(1 + x.values)) for x in P["book"]]; y0 = pd.concat(P["book"]); print(f"costs x{c:.0f}: Sharpe and average month at the book's worst fall in 2017-20 | 2020-23 | 2024 | 2025-26 || all, at the book's volatility")
        for k, X in P.items():
            y = pd.concat(X); g = y / y.std() - y0 / y0.std(); e = np.cumprod(1 + y.values * y0.std() / y.std()); rg = np.random.default_rng(0); N = len(g); s = rg.integers(0, N, (3000, N // 20 + 1)); m = g.values[((s[:, :, None] + np.arange(20)) % N).reshape(3000, -1)[:, :N]].mean(1); print(f"  {k:34s} " + " | ".join(f"{O.sr(x):.2f} {at(x, f):+.1%}" for x, f in zip(X, fall)) + f" || SR {O.sr(y):.2f} {e[-1] ** (30.4375 / N) - 1:+.1%}/mo fall {(e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min():.0%}" + (f" p {np.mean(m - g.mean() >= g.mean()):.3f}" if k != "book" else ""))
if __name__ == "__main__": show() if sys.argv[1] == "show" else run()
