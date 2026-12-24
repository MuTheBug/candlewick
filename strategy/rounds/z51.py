# fifteenth search: a second stage. All forecasts, how they looked hours ago and what the coin did since, weighed by one ridge regression that is fitted anew every month on the months before (each forecast was made before its hour). 2021-07..2024-12.
# usage: UNI=all z51.py make | look | trade
import os, sys, time
import numpy as np, pandas as pd, rounds.z33 as Z, rounds.z36 as Y, rounds.z1 as Z1, engine2 as E2
B = "qm_y8+qn_y8+qm_y12+qn_y12+4*n:y8,y12,y24~1*qj_x24"; A = dict(a=1., share=.2); D = Z.D
SETS = {"trees": ["qm_y8+qn_y8", "qm_y12+qn_y12", "qm_y24", "qm_e24"], "nets": ["n:y8", "n:y12", "n:y24", "n:y48", "n:e12", "n:e24"], "jumps": ["qj_x24", "qj_j24", "qj_v24"], "ridge": ["qr20_y12", "qr40_y12", "qr160_y12", "qr40_y24"], "places": ["qp_y8", "qp_y12", "qp_e24"]}
LAGS = (1, 2, 4, 8, 12, 24); BACK = (1, 2, 4, 8, 24); HS = (2, 4, 8, 12, 24)
def lag(x, k): o = np.full(x.shape, np.nan, x.dtype); o[k:] = x[:-k]; return o
def total(r, k): c = np.vstack([np.zeros((1, r.shape[1])), np.cumsum(np.nan_to_num(r), 0)]); o = np.full(r.shape, np.nan); o[k - 1:] = c[k:] - c[:-k]; return o
def ahead(X, h): G = X["G"]; r = np.nan_to_num(G["r"] - G["pay"]); c = np.vstack([np.zeros((1, r.shape[1])), np.cumsum(r, 0)]); n = len(r); o = np.full(r.shape, np.nan); o[:n - h] = c[h:n] - c[:n - h]; return o / (G["vol"] * (h / 24) ** .5)      # the move of the next h hours from minute 2 on, in usual moves
def own(x, U): return x - np.nanmean(np.where(U, x, np.nan), 1)[:, None]
def columns(X):      # [(name, matrix)]; G["r"][t] runs from this decision to the next, so the past ends at t - 1
    G = X["G"]; U = Z1.universe(G, 400, 1.5e6); base = own(Z.forecast(X, B), U); yield "U", U; yield "mix", base
    for g in SETS:
        for n in SETS[g]: yield n, own(Z.forecast(X, n), U)
    for k in LAGS: yield f"mix {k} h ago", lag(base, k)
    b = np.where(np.isfinite(G["beta"]), G["beta"], 1.); q = G["r"] - b * G["r"][:, [G["btc"]]]
    for k in BACK: yield f"own move {k} h", own(np.clip(lag(total(q, k), 1) / (G["vol"] * (k / 24) ** .5), -4, 4), U)
    x = np.log(G["pf"] / G["c"]); x = x - b * x[:, [G["btc"]]]; yield "own move 2 min", own(np.clip(x / (G["vol"] * (2 / 1440) ** .5), -6, 6), U)
def make(k):
    X = Z.load(k); it = columns(X); U = next(it)[1]; ys = [own(ahead(X, h), U) for h in HS]; t = i = None; N = []; O = None; ref = next(it); t, i = np.nonzero(U & np.isfinite(ref[1]) & np.isfinite(ys[-1])); O = np.zeros((len(t), 64), np.float32); O[:, 0] = ref[1][t, i]; N = [ref[0]]
    for n, m in it: O[:, len(N)] = np.nan_to_num(m[t, i]); N.append(n)
    np.savez(f"{D}/z51_{k}.npz", t=t.astype(np.int32), i=i.astype(np.int32), F=O[:, :len(N)], Y=np.stack([np.clip(y[t, i], -4, 4) for y in ys], 1).astype(np.float32), names=np.array(N), mo=X["G"]["t"][t].strftime("%Y-%m").values.astype("U7")); print(k, len(t), "rows", len(N), "columns", flush=True)
def load(): return [dict(np.load(f"{D}/z51_{k}.npz")) for k in (1, 2)]
def grams(T):      # one per month and horizon: products of all columns with each other and with the moves; the last rows, whose move is not known yet when the month ends, are left out
    sd = np.sqrt((T[0]["F"].astype(np.float64) ** 2).mean(0)); out = []
    for q, z in enumerate(T):
        z["F"] /= sd.astype(np.float32); b = np.flatnonzero(np.r_[True, z["mo"][1:] != z["mo"][:-1]]); b = np.r_[b, len(z["mo"])]
        for a, e in zip(b, b[1:]):
            tt = z["t"][a:e]; g = []
            for j, h in enumerate(HS): m = np.searchsorted(tt, tt[-1] - h); F = z["F"][a:a + m]; g.append((F.T.astype(np.float64) @ F.astype(np.float64), F.T.astype(np.float64) @ z["Y"][a:a + m, j].astype(np.float64), m)) if not len(g) else g.append((g[0][0], F.T.astype(np.float64) @ z["Y"][a:a + m, j].astype(np.float64), m))
            out.append((q, a, e, g))
    return out
def walk(T, Q, cols, j, lam, fade=0, first=2):      # forecasts of the columns cols for horizon j, month by month
    K = len(cols); GA = np.zeros((K, K)); GB = np.zeros(K); n = 0; P = [np.full(len(z["t"]), np.nan, np.float32) for z in T]; b = None; c = np.array(cols)
    for m, (q, a, e, g) in enumerate(Q):
        if m >= first: b = np.linalg.solve(GA / n + lam * np.eye(K), GB / n); P[q][a:e] = T[q]["F"][a:e][:, c] @ b.astype(np.float32)
        w = .5 ** (1 / fade) if fade else 1.; GA = GA * w + g[j][0][np.ix_(c, c)]; GB = GB * w + g[j][1][c]; n = n * w + g[j][2]
    return P, b
def worth(a, b): return float((a * b).sum() / np.sqrt((a * a).sum() * (b * b).sum()))
def ranks(t, p, y): d = pd.DataFrame({"t": t, "p": p, "y": y}); g = d.groupby("t"); a = g.p.rank(); b = g.y.rank(); a = a - a.groupby(t).transform("mean"); b = b - b.groupby(t).transform("mean"); return float(((a * b).groupby(t).sum() / np.sqrt((a * a).groupby(t).sum() * (b * b).groupby(t).sum())).mean())
def quality(T, P, j, rank=True):
    r = []
    for z, p in zip(T, P): w = np.isfinite(p) & (z["mo"] >= "2022-01"); r.append(f"worth {worth(p[w], z['Y'][w, j]):.4f}" + (f" rank {ranks(z['t'][w], p[w], z['Y'][w, j]):.4f}" if rank else ""))
    return " | ".join(r)
G_ = {**SETS, "mix": ["mix"], "lags": [f"mix {k} h ago" for k in LAGS], "moves": [f"own move {k} h" for k in BACK], "minutes": ["own move 2 min"]}
def whole(T, Q, spec, base, lam=.02):      # "GROUPS@4,12": the mean of the forecasts for these horizons as a day's rate, the first months from the mix; as large on average as the mix
    gs, hs = spec.split("@"); N = [str(x) for x in T[0]["names"]]; c = [N.index(n) for g in gs.split("+") for n in G_[g]]; R = 0
    for h in hs.split(","): h, w = ([float(x) for x in h.split("*")][::-1] if "*" in h else (float(h), 1.)); h = int(h); P, _ = walk(T, Q, c, HS.index(h), lam); R = R + w * np.array([None] + [p * (24 / h) ** .5 for p in P], object)[1:]
    a = np.isfinite(R[0]); M = T[0]["F"][:, 0]; sd = np.nanstd(base[1][T[0]["t"][a], T[0]["i"][a]]) / np.nanstd(R[0][a].astype(np.float64)); out = {}
    for k, z, p in zip((1, 2), T, R): o = base[k].copy(); w = np.isfinite(p); o[z["t"][w], z["i"][w]] = p[w] * sd; out[k] = o
    return out
_S = {}
def _do(j): tag, spec, kw = j; return tag, [Z.judge(X, Y.trade(X, _S[spec][k] if spec != "mix" else Y.F[k][B], **{**A, **kw})) for k, X in Z._X.items()]
def trade(specs, sets=({},), procs=2):
    from multiprocessing import get_context
    Y.start(B); T = load(); Q = grams(T); base = {k: Y.F[k][B] for k in (1, 2)}
    for x in specs: _S[x] = whole(T, Q, x, base) if x != "mix" else None
    T.clear()
    with get_context("fork").Pool(procs) as P: [Y.show(*r) for r in P.imap(_do, [(f"{x} {' '.join(f'{a}={b:g}' for a, b in kw.items())}", x, kw) for x in specs for kw in sets])]
if __name__ == "__main__":
    t0 = time.time()
    if sys.argv[1] == "make": [make(k) for k in (1, 2)]
    if sys.argv[1] == "look":
        T = load(); Q = grams(T); N = [str(x) for x in T[0]["names"]]; ix = {n: i for i, n in enumerate(N)}; G = {**SETS, "mix": ["mix"], "lags": [f"mix {k} h ago" for k in LAGS], "moves": [f"own move {k} h" for k in BACK], "minutes": ["own move 2 min"]}; print("ready", round(time.time() - t0), "s", flush=True)
        for j, h in ((1, 4), (3, 12)):
            for gs in ("mix", "mix+minutes", "mix+lags", "mix+moves", "mix+lags+moves+minutes", "trees+nets", "trees+nets+jumps", "trees+nets+jumps+ridge", "trees+nets+jumps+ridge+places", "trees+nets+jumps+ridge+places+lags", "trees+nets+jumps+ridge+places+moves+minutes", "trees+nets+jumps+ridge+places+lags+moves+minutes"):
                c = [ix[n] for g in gs.split("+") for n in G[g]]
                for lam in ((.02,) if gs == "mix" else (.005, .05)): P, b = walk(T, Q, c, j, lam); print(f"next {h} h, {gs}, {lam:g}: " + quality(T, P, j), flush=True)
                print("    " + ", ".join(f"{N[a]} {v:+.4f}" for a, v in zip(c, b)))
    if sys.argv[1] == "trade": trade(sys.argv[2:])
    print(round(time.time() - t0), "s")
