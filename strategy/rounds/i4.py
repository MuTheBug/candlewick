# twenty-first search (PROTOCOL21.md, rule 5): the risk of the app at Max times a number for the market's phase (rounds/i3.py), against the same risk on average at all times. Choosing years only.
# usage: UNI=all i4.py
import os, sys, time; os.environ.setdefault("UNI", "all"); sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, inspect, rounds.a3 as A3, rounds.g2 as G2, rounds.i3 as I3, limits as L, engine2 as E2; from multiprocessing import get_context
src = "".join(open(A3.__file__).readlines()); a = src.index("@nb.njit(cache=True)\ndef joint("); b = src.index("\ndef ready("); s = src[a:b]; assert s.count("min(target / v, 1e3)") == 1 and s.count("early=True):") == 1; ns = dict(np=np, nb=A3.nb, E2=E2, best=A3.best); exec(s.replace("@nb.njit(cache=True)", "@nb.njit").replace("min(target / v, 1e3)", "min(target * boost[t] / v, 1e3)").replace("early=True):", "early=True, boost=np.ones(1)):").replace("def joint(", "def joint2("), ns); joint2 = ns["joint2"]
SETS = {"no phases": None, "all times x1.07": 1.07, "all times x1.2": 1.2}      # factors for accumulation, markup, distribution, markdown
for w in ("average coin", "Bitcoin"): SETS |= {f"{w}: markup x1.5": (w, 1., 1.5, 1., 1.), f"{w}: markup x1.5, accumulation x.75": (w, .75, 1.5, 1., 1.), f"{w}: markup x2, all else x.9": (w, .9, 2., .9, .9), f"{w}: markdown x.5": (w, 1., 1., 1., .5)}
def boost(q, how, n, days=30):
    if how is None or isinstance(how, float): return np.full(n, how or 1.)
    z = np.load(f"{I3.R}_{q}.npz", allow_pickle=True); M = pd.DataFrame(z["ctx"], z["at"], columns=list(z["names"][132:])); f = I3.phase(M[f"{how[0]}: place, {days} d"].values, M[f"{how[0]}: move before, {days} d"].values); m = np.where(f >= 0, np.array(how[1:])[np.maximum(f, 0)], 1.); return pd.Series(m, z["at"]).reindex(range(n)).ffill().fillna(1.).values
def one(j):
    n, q = j; X = _X[q]; G = X["G"]; k = {**G2.SET, **G2.MAX}; eta = k.pop("eta"); B = boost(q, SETS[n], G["n"]); E, K = joint2(**A3.ready(X, _P[q], **k), eta=eta, top=2., boost=B); W = np.nan_to_num(E.astype(float)); o = {c: E2.day(G, L.run(G, W, *v, .2, 1)[0], X["A"], X["B"]) for c, v in X["P"].items()}; a, b = (int(np.searchsorted(G["t"], pd.Timestamp(X[x]))) for x in "AB"); return n, q, o, np.abs(W[a:b]).sum(1).mean(), B[a:b].mean(), np.abs(W[a:b]).sum(1)[B[a:b] > 1].mean() if (B[a:b] > 1).any() else np.nan
if __name__ == "__main__":
    t0 = time.time(); _X = {k: G2.Z.load(k) for k in (1, 2)}; _P = {k: np.load(f"{G2.Z.D}/a1_{k}.npz")["p"].astype(float) for k in (1, 2)}; print("loaded", round(time.time() - t0), "s", flush=True)
    joint2(**{k: (v[:200] if isinstance(v, np.ndarray) and len(v) == _X[2]["G"]["n"] else v) for k, v in A3.ready(_X[2], _P[2], **{k: v for k, v in {**G2.SET, **G2.MAX}.items() if k != "eta"}).items()} | {"t0": 3}, eta=.02, top=2., boost=np.ones(200))      # compiled once, for all workers
    with get_context("fork").Pool(int(os.environ.get("PROCS", "3"))) as Q: R = {(n, q): r for n, q, *r in Q.imap_unordered(one, [(n, q) for q in (1, 2) for n in SETS])}
    print("a month, Sharpe, worst fall, a month at the worst fall without phases (relative); held on average (while the risk is raised), average factor; 2021-07..2023-12 | 2024")
    for n in SETS:
        o = []
        for q in (1, 2): d0, d = R["no phases", q][0]["limit"], R[n, q][0]["limit"]; at = G2.T.at(d, G2.T.fall(d0)); o.append(f"{G2.month(d):+.1%} {d.mean() / d.std() * 365 ** .5:.2f} {-G2.T.fall(d):.0%} {at:+.1%} ({np.log1p(at) / np.log1p(G2.month(d0)) - 1:+.1%}) {R[n, q][1]:.1f}x ({R[n, q][3]:.1f}x) x{R[n, q][2]:.2f}")
        print(f"   {n:42s} " + " | ".join(o))
    print(round(time.time() - t0), "s")
