# fifteenth search, for the app: its replay of the last 60 days starts from no positions. For the first 20 days the book's own risk is not known yet, its scale k is 0 and the limits (which are divided by k) hold nothing back, so what the engine wants of single coins runs free, and one of them jumping in those days makes the book look riskier than it is for weeks. Does a usual scale for the limits in those days bring the app's positions closer to the tested ones?
# usage: UNI=all [DATA=data/new] z65.py early|dry|test EVERY K ...      (a replay every EVERY hours; K: the scale for the limits until the own risk is known, 0: none; the tested book's own is .54 to .92, usually .71)
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, rounds.z33 as Z, rounds.z36 as Y, rounds.z41 as T
from multiprocessing import get_context
BACK = 60
def replay(X, p, t, first):      # what the app would hold at hour t: 60 days from no positions
    a = 24 * ((t + 1) // 24 - BACK); lo = a - 4; G, n = X["G"], t + 1 - lo; pad = -(n - 3) % 4; C, t0 = X["M"]; d0 = (a - 1 - t0) // 24; s = slice(lo, t + 1)
    more = lambda x, v=None: np.concatenate([x, np.repeat(x[-1:] if v is None else np.full_like(x[-1:], v), pad, 0)]); g = {k: more(v[s]) if isinstance(v, np.ndarray) and k in ("U", "adv", "vol", "beta", "cost", "pf") else more(v[s], 0) if k in ("r", "pay") else v for k, v in G.items() if k in ("U", "adv", "vol", "beta", "cost", "pf", "r", "pay", "btc", "eth", "syms")}; g["n"] = n + pad
    return Y.trade(dict(G=g, bk=more(X["bk"][s]), M=(C[d0:], 3)), more(p[s], np.nan), first=first, **T.FROZEN["set"])[n - 1]
def _do(q): t, f = q; return replay(_X, _p, t, f)
if __name__ == "__main__":
    t0 = time.time(); _X = X = Z.load({"early": 1, "dry": 2, "test": 3}[sys.argv[1]]); G = X["G"]; _p = p = Z.forecast(X, T.FROZEN["mix"]); W = np.nan_to_num(Y.trade(X, p, **T.FROZEN["set"])); a, b = (int(np.searchsorted(G["t"], pd.Timestamp(X[q]))) for q in "AB"); b = min(b, G["n"]); lo = max(a, X["M"][1] + 1 + 24 * BACK); at = np.arange(lo, b, int(sys.argv[2])); at = at[(at + 1) % 24 != 0]
    with get_context("fork").Pool(int(os.environ.get("PROCS", "3"))) as Q:
        for f in map(float, sys.argv[3:]):
            R = Q.map(_do, [(t, f) for t in at], chunksize=1); x = np.array(R); y = W[at]; gx, gy = np.abs(x).sum(1), np.abs(y).sum(1); o = gx / gy
            print(f"limits at scale {f:g} at first: positions differ by {np.mean(np.abs(x - y).sum(1) / gy):.3f} on average, at most {np.max(np.abs(x - y).sum(1) / gy):.3f}; their size {o.mean():.3f} of the tested, 5% to 95% {np.percentile(o, 5):.2f} to {np.percentile(o, 95):.2f}, least {o.min():.2f} on {G['t'][at[o.argmin()]]}; {len(at)} replays", round(time.time() - t0), "s", flush=True)
