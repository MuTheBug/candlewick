# twenty-second search (PROTOCOL22.md, rule 6): the app 0.29.0 with a second stage of rounds/j4.py on top of its own kind of models, stages refitted every January. The forecasts are kept as wide as the app's hour by hour: more risk is no gain. From January 2022. Choosing years only.
# usage: UNI=all [LEVEL=Extreme] [PROCS=n] [WIDE=0: as they come] [LATE=h: the second stage h hours late] j5.py NAME:WEIGHT ...      (NAME: of YEARLY=1 j4.py fit; several second stages joined by / are averaged)
import os, sys, time; os.environ.setdefault("UNI", "all"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, rounds.a3 as A3, rounds.g2 as G2, rounds.j4 as J4, limits as L, engine2 as E2; from multiprocessing import get_context
LEVEL = {**G2.MAX, **({"target": 1.2} if os.environ.get("LEVEL") == "Extreme" else {})}; START = {1: "2022-01-01", 2: "2024-01-01"}; COSTS = ("limit", "2 bps through"); WIDE = os.environ.get("WIDE", "1") != "0"
def extra(q, name):      # what the second stage says, [hour, coin], in the units of the app's forecasts; known every 4 hours, kept for the three after
    z = J4.I2.rows(); s = np.mean([J4.stage(n, J4.O + "y")[0] for n in name.split("/")], 0); m = z["mix"].astype(float); y = .5 * (np.nan_to_num(z["y12"]) + np.nan_to_num(z["y24"])); K = (y * m).sum() / (m * m).sum(); a = 0 if q == 1 else z["n"][0]; w = z["part"][q - 1]; o = np.full(_P[q].shape, np.nan); o[w["t"], w["i"]] = s[a:a + len(w["t"])] / K; late = int(os.environ.get("LATE", "0")); o = np.vstack([np.full((late, o.shape[1]), np.nan), o[:len(o) - late]]) if late else o; return np.nan_to_num(pd.DataFrame(o).ffill(limit=3).values)
def width(G, p): m, U, v = E2.neutral(G, p * G["vol"]); return np.sqrt((np.where(U, m / v, 0.) ** 2).sum(1) / np.maximum(U.sum(1), 1))
def one(j):
    n, q = j; X = _X[q]; G = X["G"]; p = _P[q]
    if n != "the app": f, w = n.rsplit(":", 1); r = p + float(w) * extra(q, f); p = r * np.nan_to_num(width(G, p) / np.maximum(width(G, r), 1e-12), nan=1.)[:, None] if WIDE else r
    W = np.nan_to_num(A3.trade(X, p, **{**G2.SET, **LEVEL})); o = {}
    for c in COSTS: net, _, tr = L.run(G, W, *X["P"][c], .2, 1); o[c] = E2.day(G, net, START[q], X["B"])
    a = int(np.searchsorted(G["t"], pd.Timestamp(START[q]))); return n, q, o, np.abs(tr[a:]).sum() / (len(W) - a) * 24
if __name__ == "__main__":
    t0 = time.time(); _X = {k: G2.Z.load(k) for k in (1, 2)}; _P = {k: np.load(f"/dev/shm/i7_{k}.npy").astype(float) for k in (1, 2)}; N = ["the app"] + ARGS; J4.I2.rows()
    with get_context("fork").Pool(int(os.environ.get("PROCS", "4"))) as Q: O = {(n, q): r for n, q, *r in Q.imap_unordered(one, [(n, q) for q in (1, 2) for n in N], chunksize=1)}
    S = {(n, c): pd.concat([O[n, q][0][c] for q in (1, 2)]) for n in N for c in COSTS}; sh = lambda d: d.mean() / d.std() * 365 ** .5; base = next((n for n in N if n.startswith("had:")), None); print(f"{'Extreme' if LEVEL['target'] > 1 else 'Max'}, {'forecasts as wide as the app has them' if WIDE else 'forecasts as they come'}: a month, Sharpe, worst fall in 2022, 2023, 2024; over the three years: a month at the app's swings, gain in Sharpe (luck p) against the app | against the yardstick; traded a day")
    for c in COSTS:
        print(c); a = S["the app", c]
        for n in N:
            d = S[n, c]; Y = [(d[str(y)], a[str(y)]) for y in (2022, 2023, 2024)]; k = lambda b: "%+.2f (%.3f)" % G2.T.luck(d, S[b, c]) if b and b != n else "-"; good = all(sh(x) > sh(y) and G2.month(x) > G2.month(y) for x, y in Y) and n != "the app"
            print(f"   {n:30s} " + " | ".join(f"{G2.month(x):+.1%} {sh(x):.2f} {-G2.T.fall(x):.0%}" for x, _ in Y) + f" || {G2.month(d * (a.std() / d.std())):+.1%}, {k('the app') if n != 'the app' else '-'} | {k(base)}; {O[n, 1][1]:.1f}x {O[n, 2][1]:.1f}x" + ("   better in each year" if good else ""), flush=True)
    print(round(time.time() - t0), "s")
