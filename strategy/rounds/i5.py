# twenty-first search (PROTOCOL21.md, rule 4): the app at Max with the second stage of rounds/i2.py on top of its forecasts. From January 2022, when there is a second stage. Choosing years only.
# usage: UNI=all [LEARN=1] [LEVEL=Extreme] i5.py NAME:WEIGHT[:HALFLIFE] ...      (NAME: of /dev/shm/i2_NAME.npy or i6_NAME.npy, joined by + for the mean of several; WEIGHT: 1 as it was fitted; HALFLIFE: hours over which it is smoothed; LEARN: on top of the models of each January that learn, rounds/i7.py)
import os, sys, time; os.environ.setdefault("UNI", "all"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, rounds.a3 as A3, rounds.g2 as G2, limits as L, engine2 as E2; from multiprocessing import get_context
R = "/dev/shm/i1"; LEVEL = {**G2.MAX, **({"target": 1.2} if os.environ.get("LEVEL") == "Extreme" else {})}; START = {1: "2022-01-01", 2: "2024-01-01"}
def extra(q, n, half):      # what the second stage says, [hour, coin], in the units of the app's forecasts; known every 4 hours, kept for the three after
    s = np.mean([np.load(f"/dev/shm/{'i2' if os.path.exists(f'/dev/shm/i2_{x}.npy') else 'i6'}_{x}.npy") for x in n.split("+")], 0); z = [np.load(f"{R}_{k}.npz", allow_pickle=True) for k in (1, 2)]; m = np.concatenate([a["mix"] for a in z]).astype(float); y = np.concatenate([.5 * (np.nan_to_num(a["y12"]) + np.nan_to_num(a["y24"])) for a in z]); K = (y * m).sum() / (m * m).sum(); a = 0 if q == 1 else len(z[0]["t"]); w = z[q - 1]; o = np.full(_P[q].shape, np.nan); o[w["t"], w["i"]] = s[a:a + len(w["t"])] / K
    if half: b = pd.DataFrame(o[3::4]).ewm(halflife=half / 4, min_periods=1, ignore_na=False).mean().values; o[3::4] = np.where(np.isfinite(o[3::4]), b, np.nan)
    return np.nan_to_num(pd.DataFrame(o).ffill(limit=3).values)
def falls(d):      # the five deepest falls that do not overlap, their mean
    e = (1 + d).cumprod(); f = e / e.cummax() - 1; o = []
    for _ in range(5):
        if f.min() >= 0: break
        b = f.idxmin(); a = e[:b].idxmax(); z = e[b:]; z = z[z >= e[a]]; o.append(f.min()); f[(f.index >= a) & (f.index <= (z.index[0] if len(z) else e.index[-1]))] = 0
    return -float(np.mean(o))
def one(j):
    n, q = j; X = _X[q]; p = _P[q]
    if n != "none": f = n.split(":"); p = p + float(f[1]) * extra(q, f[0], float(f[2]) if len(f) > 2 else 0)
    W = np.nan_to_num(A3.trade(X, p, **{**G2.SET, **LEVEL})); G = X["G"]; o = {}
    for c, v in X["P"].items(): net, _, tr = L.run(G, W, *v, .2, 1); o[c] = E2.day(G, net, START[q], X["B"])
    a = int(np.searchsorted(G["t"], pd.Timestamp(START[q]))); return n, q, o, np.abs(W[a:]).sum(1).mean(), np.abs(tr[a:]).sum() / (len(W) - a) * 24
if __name__ == "__main__":
    t0 = time.time(); _X = {k: G2.Z.load(k) for k in (1, 2)}; _P = {k: (np.load(f"/dev/shm/i7_{k}.npy") if os.environ.get("LEARN") else np.load(f"{G2.Z.D}/a1_{k}.npz")["p"]).astype(float) for k in (1, 2)}; N = ["none"] + ARGS
    with get_context("fork").Pool(int(os.environ.get("PROCS", "4"))) as Q: O = {(n, q): r for n, q, *r in Q.imap_unordered(one, [(n, q) for q in (1, 2) for n in N], chunksize=1)}
    print("a month, Sharpe, worst fall, a month at the worst fall without it (relative), traded a day, t of the difference; mean of the five deepest falls; a month at the app's swings (relative); 2022-23 | 2024")
    for c in ("limit", "2 bps through"):
        print(c)
        for n in N:
            o = []
            for q in (1, 2): d0, d = O["none", q][0][c], O[n, q][0][c]; at = G2.T.at(d, G2.T.fall(d0)); o.append(f"{G2.month(d):+.1%} {d.mean() / d.std() * 365 ** .5:.2f} {-G2.T.fall(d):.0%} {at:+.1%} ({np.log1p(at) / np.log1p(G2.month(d0)) - 1:+.1%}) {O[n, q][2]:.1f}x t {(lambda x: x.mean() / max(x.std(), 1e-12) * len(x) ** .5)(np.log1p(d) - np.log1p(d0)):+.1f} falls {-falls(d):.0%} swings {(lambda v: f'{v:+.0%} ({np.log1p(v) / np.log1p(G2.month(d0)) - 1:+.1%})')(G2.month(d * (d0.std() / d.std())))}")
            print(f"   {n:34s} " + " | ".join(o), flush=True)
    print(round(time.time() - t0), "s")
