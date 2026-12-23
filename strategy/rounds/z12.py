# fourteenth search, idea 4d: a third kind of model: thousands of random combinations of the readings and one ridge regression on them (cheap to fit, wrong in other places than trees and small networks).
# usage: UNI=all z12.py NAME SEED GROUPS [every=6 units=4000 see=both wide=1.0 lam=0.003 fade=0]   -> data/z10a_<END>_<NAME>_net<SEED>.npy
import os, sys, time
import numpy as np, pandas as pd, second_fit as SF, rounds.z10 as Z10
from rounds.z10 import END, D, A_
def fit(Z, P, N, seed, every=6, first="2021-07-01", last="2024-01-01", units=4000, see="both", wide=1., lam=.003, fade=0, say_=True):
    from scipy.linalg import cho_factor, cho_solve
    t0 = time.time(); ti = Z["ti"]; HS = SF.HS; Y = np.stack([SF.label(Z, "y", h) for h in SF.OUT] + [SF.label(Z, "e", h) for h in SF.OUT], 1).astype(np.float32); X = Z10.Rows(P); same, R = Z10.places(Z, P, N); d = [x for x in pd.date_range(first, last, freq=f"{every}MS") if x < pd.Timestamp(last)]; out = np.full(Y.shape, np.nan, np.float32); rg = np.random.default_rng(seed); W = b = None
    for a, e in zip(d, d[1:] + [None]):
        s, z = SF.row(a), SF.row(e) if e is not None else 10 ** 9; tr = np.where(ti < s - 50)[0]; te = np.where((ti >= s) & (ti < z))[0]; K = SF.knots(X[tr[:: max(1, len(tr) // 60000)]])
        def look(i):      # the readings of rows i: each in its usual shape, its place, or both
            r = np.asarray(R[i], np.float32) * 1.7
            if see == "place": return np.hstack([SF.bell(X[i], K)[:, same], r])
            x = SF.bell(X[i], K); return x if see == "raw" else np.hstack([x, r])
        F = look(tr[:2]).shape[1]
        if W is None: W = (rg.standard_normal((F, units)) * wide / F ** .5).astype(np.float32); b = rg.uniform(0, 2 * np.pi, units).astype(np.float32)
        phi = lambda i: np.cos(look(i) @ W + b); sd = np.nanstd(Y[tr], 0); A = np.zeros((units, units), np.float32); B = np.zeros((units, Y.shape[1]), np.float32); n = 0.; mean_ = np.zeros(units, np.float32)
        for k in range(0, len(tr), 50000):
            i = tr[k:k + 50000]; p = phi(i); w = np.ones(len(i), np.float32) if not fade else (.5 ** ((s - ti[i]) / 24 / 30.4 / fade)).astype(np.float32); y = np.nan_to_num(Y[i] / sd) * w[:, None]; A += (p * w[:, None]).T @ p; B += p.T @ y; n += w.sum(); mean_ += (p * w[:, None]).sum(0)
        A[np.diag_indices(units)] += lam * n; C = cho_solve(cho_factor(A.astype(np.float64)), B.astype(np.float64)).astype(np.float32)
        for k in range(0, len(te), 50000): i = te[k:k + 50000]; out[i] = phi(i) @ C * sd
        say_ and print("  random", seed, a.date(), F, "inputs", round(time.time() - t0), "s", flush=True)
    return out
if __name__ == "__main__":
    t0 = time.time(); nm, seed, gr = sys.argv[1], int(sys.argv[2]), sys.argv[3].split(","); num = lambda x: float(x) if "." in x else int(x) if x.isdigit() else x; kv = {a.split("=")[0]: num(a.split("=")[1]) for a in sys.argv[4:]}; Z, X = SF.table(END); P, N = Z10.inputs(gr, Z); o = fit(Z, P, N, seed, **kv); s = np.asarray(X[:, SF.SHARE]); p = np.mean([SF.daily(o[:, j], h) for j, h in enumerate(SF.OUT)] + [SF.daily(o[:, 3 + j], h) * s for j, h in enumerate(SF.OUT)], 0)
    p = p - pd.Series(p).groupby(Z["ti"]).transform("mean").values; np.save(f"{D}/z10{A_}_{END}_{nm}_net{seed}.npy", p.astype(np.float32)); Z10.say(f"{nm} {seed} {' '.join(sys.argv[4:])}", Z, p); print("  ", round(time.time() - t0), "s", flush=True)
