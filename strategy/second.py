"""The second engine (eleventh search): its inputs and what it learns from, at 00:00, 04:00, ... for the 200 most traded coins over $3M a day.
51 inputs of the first engine (relearn.py), 11 on what a coin did beyond what all the others explain, 25 on open interest and the share of accounts that are long.
Two labels per horizon: the move without the market ("y") and the move beyond the peers ("e"), both from the price two minutes after the decision, in units of the coin's usual size.
usage: second.py inputs END | second.py field END SHARD NSHARDS | second.py join END NSHARDS      (UNI=wide; with DATA=data/new for December 2026)"""
import os, sys, time
ALL = os.environ.get("UNI") == "all"; os.environ["UNI"] = "all" if ALL else "wide"; PH = int(os.environ.get("PHASE", 0)); NAME = ("s2a" if ALL else "s2") + (f"h{PH}" if PH else "")      # UNI=all: every coin over $1M a day -> data/s2a_...; PHASE=1, 2, 3: the rows one, two, three hours after the 4-hour marks, from July 2021 on (with the test years: from 2024 on), only to forecast
import numpy as np, pandas as pd, numba as nb, tails as TL, relearn as RL, engine2 as E2
D = TL.D; HS = (4, 8, 12, 24, 48); KS = (1, 4, 12, 24, 72, 168, 720); LEAD = (1, 4, 24); HL, SHRINK, FLOOR = 180., .4, .08; WARM, OLD = 199 * 6, 6      # correlations: 4-hour moves of up to 199 days, the last day left out, so that a move is not judged by itself
FIELD = [f"beyond peers {k}h" for k in KS] + [f"peers say {k}h" for k in LEAD] + ["share beyond peers"]
@nb.njit(cache=True)
def add(S, W, z, live, a):      # one more 4-hour bar: sums of products and their weights, fading by a
    N = len(z)
    for i in range(N):
        for j in range(i + 1):
            S[i, j] *= a; W[i, j] *= a
            if live[i] and live[j]: S[i, j] += z[i] * z[j]; W[i, j] += 1.
@nb.njit(cache=True)
def shape(S, W, act, s):      # correlations between the coins of `act`, a share s of the way towards one common movement
    n = len(act); C = np.ones((n, n)); K = np.zeros((n, n), np.bool_); b = np.zeros(n); tot = 0.; cnt = 0
    for p in range(n):
        for q in range(p):
            i, j = max(act[p], act[q]), min(act[p], act[q]); w = W[i, j]
            if w > 30:
                d = np.sqrt(S[i, i] / max(W[i, i], 1e-9) * S[j, j] / max(W[j, j], 1e-9))
                if d > 0: C[p, q] = C[q, p] = min(max(S[i, j] / w / d, -.95), .98); K[p, q] = K[q, p] = True
    for p in range(n):
        u = 0.; v = 0
        for q in range(n):
            if K[p, q]: u += C[p, q]; v += 1
        b[p] = u / v if v else .5
        if v: tot += b[p]; cnt += 1
    m = np.sqrt(max(tot / max(cnt, 1), .01))
    for p in range(n): b[p] = min(max(b[p] / m, .05), .97)
    for p in range(n):
        for q in range(n):
            if p != q: o = b[p] * b[q]; C[p, q] = (1 - s) * C[p, q] + s * o if K[p, q] else o
    return C
def inverse(C, low=FLOOR): L, V = np.linalg.eigh(C); K = (V * np.maximum(L, low)) @ V.T; d = np.sqrt(np.diag(K)); return np.linalg.inv(K / np.outer(d, d))      # correlations estimated pair by pair need not fit together: mend, then invert
def total(x, k): c = np.vstack([np.zeros((1, x.shape[1])), np.cumsum(np.nan_to_num(x), 0, dtype=np.float64)]); o = np.full(x.shape, np.nan, np.float32); o[k - 1:] = c[k:] - c[:-k]; return o
def lagged(v, k): return np.concatenate([np.repeat(v[:1], k, 0), v[:-k]])
def fills(G): m2 = np.array(E2.minutes(G, ["m2"])["m2"]); c = pd.DataFrame(G["c"]).ffill(limit=72).values; pf = np.full(c.shape, np.nan, np.float64); pf[:-1] = np.where(np.isfinite(m2[1:]), m2[1:], c[:-1]); return np.where(np.isfinite(c), pf, np.nan)
def ahead(pf, fund, H): n = len(pf); y = np.full(pf.shape, np.nan, np.float32); f = np.vstack([np.zeros((1, pf.shape[1])), np.cumsum(fund, 0, dtype=np.float64)]); y[:n - H] = pf[H:] / pf[:n - H] - 1 - (f[H + 1:n + 1] - f[1:n - H + 1]); y[n - 1 - H:] = np.nan; return y
def field(G, rows, Y=None, warm=WARM):      # rows: decisions (ascending). For each coin in the universe: FIELD, and with Y (hours x coins, in usual sizes) also the labels beyond the peers. warm: 4-hour bars of history before the first one
    U, v = G["U"], G["vol"]; ever = np.where(U.any(0))[0]; r = np.nan_to_num(G["r"][:, ever]); v = v[:, ever]; U = U[:, ever]; lc = np.log(G["c"][3::4][:, ever]); r4 = np.diff(lc, axis=0, prepend=np.nan); vl = np.vstack([np.full((1, len(ever)), np.nan), v[3::4][:-1]]) * 2; live = np.isfinite(r4) & np.isfinite(vl); z4 = np.where(live, np.clip(r4 / vl, -5, 5), 0.); rows = np.asarray(rows); X = {k: np.clip(np.nan_to_num(total(r, k)[rows] / (lagged(v, k)[rows] * k ** .5)), -8, 8) for k in KS}; N = len(ever); S, W = np.zeros((N, N)), np.zeros((N, N)); a = .5 ** (1 / HL); q = max(0, (rows[0] + 1) // 4 - OLD - warm); o, e, ti, ci = [], [], [], []
    for j, t in enumerate(rows):
        while q <= (t + 1) // 4 - 1 - OLD: add(S, W, z4[q], live[q], a); q += 1
        act = np.where(U[t])[0]
        if len(act) < 5: continue
        P = inverse(shape(S, W, act, SHRINK)); s = 1 / np.sqrt(np.diag(P)); x = np.stack([X[k][j, act] for k in KS]); g = x @ P * s; o.append(np.vstack([g, [x[KS.index(k)] - g[KS.index(k)] * s for k in LEAD], s[None]]).T.astype(np.float32)); ti.append(np.full(len(act), t)); ci.append(ever[act])
        if Y is not None: y = np.stack([Y[h][t, ever[act]] for h in HS]); e.append(np.where(np.isfinite(y), np.nan_to_num(np.clip(y, -8, 8)) @ P * s, np.nan).T.astype(np.float32))
    return np.vstack(o), np.concatenate(ti), np.concatenate(ci), (np.vstack(e) if Y is not None else None)
def decisions(G): r = np.arange(G["n"])[3 + PH::4]; return r[r >= (13127 if G["n"] < 36000 else 35063)] if PH else r
if __name__ == "__main__":
    t0 = time.time(); what, end = sys.argv[1:3]; HOME = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data"); f = lambda x: f"{HOME}/{NAME}_{end}_{x}"; G = TL.base(E2.load(end)); rows = decisions(G)
    if what == "inputs":
        from rounds.w4 import crowd
        X, names, hi, ci, be = RL.inputs(G, RL.premium(G), rows); C = crowd(G, hi, ci); np.save(f("X1.npy"), X); np.save(f("X3.npy"), np.stack([np.where(np.isfinite(x), x, np.nan).astype(np.float32) for x in C.values()], 1)); pf = fills(G); Y = {}
        for H in HS: y = ahead(pf, G["fund"], H); mk = np.nanmean(np.where(G["U"], y, np.nan), 1); Y[f"y{H}"] = (y - np.nan_to_num(be, nan=1.) * mk[:, None])[hi, ci].astype(np.float32)
        np.savez(f("rows.npz"), names=np.array(names + FIELD + list(C)), ti=hi.astype(np.int32), ci=ci.astype(np.int32), syms=G["syms"], vol=G["vol"][hi, ci], cost=G["cost"][hi, ci], **Y); print("rows", X.shape, "coins", len(G["syms"]), round(time.time() - t0), "s", flush=True)
    elif what == "field":
        i, n = int(sys.argv[3]), int(sys.argv[4]); rows = rows[G["U"][rows].any(1)]; b = np.linspace(0, len(rows), n + 1).astype(int); pf = fills(G); u = {H: (ahead(pf, G["fund"], H) / (G["vol"] * H ** .5)).astype(np.float32) for H in HS}; o, ti, ci, e = field(G, rows[b[i]:b[i + 1]], u); np.savez(f(f"field{i}.npz"), o=o, ti=ti, ci=ci, e=e); print("field", i, o.shape, round(time.time() - t0), "s", flush=True)
    elif what == "join":
        n = int(sys.argv[3]); z = dict(np.load(f("rows.npz"), allow_pickle=True)); ti, ci = z["ti"], z["ci"]; N = len(G["syms"]); key = ti.astype(np.int64) * N + ci; X1, X3 = np.load(f("X1.npy"), mmap_mode="r"), np.load(f("X3.npy"), mmap_mode="r"); X = np.lib.format.open_memmap(f("X.npy"), "w+", np.float32, (len(ti), X1.shape[1] + len(FIELD) + X3.shape[1])); X[:] = np.nan; a = X1.shape[1]; X[:, :a] = X1; X[:, a + len(FIELD):] = X3; E = np.full((len(ti), len(HS)), np.nan, np.float32); got = 0
        for i in range(n): q = np.load(f(f"field{i}.npz")); k = np.searchsorted(key, q["ti"].astype(np.int64) * N + q["ci"]); assert (key[k] == q["ti"].astype(np.int64) * N + q["ci"]).all(); X[k, a:a + len(FIELD)] = q["o"]; E[k] = q["e"]; got += len(k)
        X.flush(); np.savez(f("rows.npz"), **z, **{f"e{h}": E[:, i] for i, h in enumerate(HS)}); [os.remove(f(x)) for x in ["X1.npy", "X3.npy"] + [f"field{i}.npz" for i in range(n)]]; print("table", X.shape, "with peers", got, "names", len(z["names"]), round(time.time() - t0), "s", flush=True)
