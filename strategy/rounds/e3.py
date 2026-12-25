# nineteenth search (PROTOCOL19.md): at Max (at most 10 times the account), what makes more of the same leverage? 2021-07..2024-12 only.
# usage: UNI=all e3.py small SPEC ... | UNI=all e3.py big SPEC ...      SPEC: NAME:key=value,key=value; keys: eta (price on every dollar held, share of a usual forecast an hour), risk (times Max's), p (a forecast saved by e4.py), short, kap, dear (what a trade is asked to bring back: a/b/c, bps + share of the slippage counted + share of the tick), ..., money (small), even (d1.py)
import os, sys, time; os.environ.setdefault("UNI", "all"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, rounds.d1 as D1, rounds.a3 as A3, rounds.z33 as Z, rounds.z36 as Y; from multiprocessing import get_context
MAX = dict(target=.8, mg=10., wide=.5, short=.1); HERE = {}
def spec(s):
    n, _, r = s.partition(":"); k = {a: (v if a == "p" else tuple(map(float, v.split("/"))) if "/" in v else float(v)) for a, v in (x.split("=") for x in r.split(",") if x)}; return n, k
def forecast(q, name): return np.load(f"{Z.D}/a1_{q}.npz")["p"].astype(float) if not name else np.load(f"/dev/shm/e4_{name}_{q}.npy").astype(float)
def book(X, q, k): k = dict(k); r = k.pop("risk", 1.); p = forecast(q, k.pop("p", None)); [k.pop(x, None) for x in ("money", "even")]; return np.nan_to_num(A3.trade(X, p, **{**MAX, "target": .8 * r, **k})).astype(np.float32)
def one(j):
    kind, (n, k), q = j; X = HERE[q]; W = book(X, q, k); a, b = (int(np.searchsorted(X["G"]["t"], pd.Timestamp(X[z]))) for z in "AB")
    if kind == "big": R = Z.judge(X, W); return n, q, {c: r[0] for c, r in R.items()}, f"holds {np.abs(W[a:b]).sum(1).mean():.2f}x, traded {np.abs(R['limit'][2]).sum() / len(R['limit'][0]):.1f}x a day"
    h, m, g = D1.small(X, W, 2., k.get("money", 200.), X["A"], X["B"], even=k.get("even", 0.)); return n, q, {"limit": D1.days(h)}, f"holds {g.mean():.2f}x (at most {g.max():.1f}), {m[0]:.0f} coins, {m[1]:.0f} orders, {m[2]:.1f}x a day, {m[3]:.2f}x beside"
def tail(d): return f"worst day {d.min():.0%}, 1 in 100 {np.quantile(d, .01):.1%}, 3 days {((1 + d).rolling(3).apply(np.prod, raw=True) - 1).min():.0%}"
def gain(a, b, L=20):      # how sure is it that a grows faster than b? mean daily difference of the logs over its spread, from means of L days
    x = (np.log1p(a) - np.log1p(b)).dropna().values; x = x[:len(x) // L * L].reshape(-1, L).mean(1); return x.mean() / (x.std(ddof=1) / len(x) ** .5)
def line(d): m = D1.month(d); return f"{m:+.1%} a month, Sharpe {D1.sharpe(d):.2f}, fall {D1.fall(d):.0%}, {tail(d)}"
if __name__ == "__main__":
    t0 = time.time(); J = [spec(s) for s in ARGS[1:]]; HERE.update({q: Z.load(q) for q in (1, 2)}); [A3.tick(X) for X in HERE.values()] if any("dear" in k for _, k in J) else None; print("loaded", round(time.time() - t0), "s", flush=True); O = {}
    with get_context("fork").Pool(int(os.environ.get("PROCS", 4))) as P:
        for n, q, R, s in P.imap_unordered(one, [(ARGS[0], j, q) for q in (1, 2) for j in J]): O[n, q] = (R, s)
    for n, k in J:
        for q in (1, 2): R, s = O[n, q]; print(f"{n[:34]:34s} {'21-23' if q == 1 else '2024 '} {line(R['limit'])}" + (f" | 2 bps through {D1.month(R['2 bps through']):+.1%}" if len(R) > 1 else "") + (f" | against the first: t {gain(R['limit'], O[J[0][0], q][0]['limit']):+.1f}" if n != J[0][0] else "") + f" | {s}", flush=True)
    pd.to_pickle(O, f"/dev/shm/e3_{ARGS[0]}.pkl"); print(round(time.time() - t0), "s")
