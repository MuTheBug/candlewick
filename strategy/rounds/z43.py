# fifteenth search: the kept monthly networks' ten outputs for the rows at and between the marks, light on disk and memory (places made on the way, month by month, for all networks at once).
# usage: UNI=all [DATA=data/new END=2026-12-22] z43.py FIRST LAST PHASES(0123) NAME_netSEED[:NAME_netSEED...]     -> data/z10a[h1..3]_<END>_<NAME>_outs.npy, and the forecast itself (12, 24, 48 h, both kinds) where it is missing
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, numba as nb, second_fit as SF, rounds.z10 as Z10, rounds.z21 as Z21
END, D = Z10.END, SF.D
@nb.njit(cache=True)
def places(x, at):      # as second_fit.place: among the coins of the hour, -1..1, equal values share the mean place, missing = 0
    o = np.zeros(x.shape, np.float32); v = np.empty(4000, np.float32); ix = np.empty(4000, np.int64)
    for j in range(x.shape[1]):
        for h in range(len(at) - 1):
            n = 0
            for i in range(at[h], at[h + 1]):
                if x[i, j] == x[i, j]: v[n] = x[i, j]; ix[n] = i; n += 1
            if n == 0: continue
            q = np.argsort(v[:n]); a = 0
            while a < n:
                b = a
                while b + 1 < n and v[q[b + 1]] == v[q[a]]: b += 1
                p = (((a + b) / 2 + 1) / n - .5) * 2
                for m in range(a, b + 1): o[ix[q[m]], j] = p
                a = b + 1
    return o
if __name__ == "__main__":
    import jax
    t0 = time.time(); first, last, phases, nets = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4].split(":"); f_ = jax.jit(SF.net); d = [x for x in pd.date_range(first, last, freq="MS") if x < pd.Timestamp(last)]
    for h in map(int, phases):
        T = Z21.table(h); ti = T[0]; H = f"h{h}" if h else ""; O = {}
        for n in nets: f = f"{D}/z10a{H}_{END}_{n}_outs.npy"; O[n] = np.load(f).astype(np.float32) if os.path.exists(f) else np.full((len(ti), 10), np.nan, np.float32)
        for a, b in zip(d, d[1:] + [pd.Timestamp(last)]):
            te = np.where((ti >= SF.row(a)) & (ti < SF.row(b)))[0]
            if not len(te): continue
            x = Z21.some(T, te).astype(np.float32); u, c = np.unique(ti[te], return_index=True); at = np.r_[c, len(te)]; same = np.load(f"{Z10.KEEP(nets[0])}_{a.date()}.npz")["same"]; R = places(x[:, ~same], at); t = np.repeat(np.arange(len(u)), np.diff(at)); p = np.arange(len(te)) - at[t]; m = np.zeros((len(u), np.diff(at).max()), np.float32); m[t, p] = 1
            for n in nets:
                z = np.load(f"{Z10.KEEP(n)}_{a.date()}.npz"); assert (z["same"] == same).all(); X = np.zeros(m.shape + (x.shape[1],), np.float32); X[t, p] = np.hstack([SF.bell(x[:, same], z["knots"]), R.astype(np.float16).astype(np.float32)]); Q = {k: z[k] for k in z.files if k not in ("knots", "sd", "see", "same")}; O[n][te] = np.concatenate([np.asarray(f_(Q, X[q:q + 128], m[q:q + 128])) for q in range(0, len(X), 128)])[t, p] * z["sd"]
        s = np.asarray(T[1][:, SF.SHARE])
        for n in nets: f = f"{D}/z10a{H}_{END}_{n}"; "check" in sys.argv or np.save(f"{f}_outs.npy", O[n].astype(np.float16)); q = Z10.mean(O[n], s); e = os.path.exists(f"{f}.npy"); g = np.load(f"{f}.npy") if e else q; k = np.isfinite(q) & np.isfinite(g); print(n, "hours after the mark", h, f"rows {np.isfinite(q).sum()}", f"against the kept forecast: alike {np.corrcoef(q[k], g[k])[0, 1]:.5f}, slope {(q[k] * g[k]).sum() / (g[k] ** 2).sum():.4f}" if e else "", round(time.time() - t0), "s", flush=True); e or "check" in sys.argv or np.save(f"{f}.npy", q.astype(np.float32))
