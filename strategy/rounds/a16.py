# sixteenth search: how long can one set of models go on by learning alone? The models of January 2022 and of January 2023 used until the end of 2024 (rows of every fourth hour), beside the ones of each January and new ones every month. Looks at forecasts only.
# usage: UNI=all DATA=data/new END=2026-12-22 a16.py trees NAME H | nets
import os, sys, time; os.environ.setdefault("UNI", "all"); os.environ.setdefault("XLA_FLAGS", "--xla_cpu_multi_thread_eigen=false intra_op_parallelism_threads=1"); os.environ.setdefault("JAX_PLATFORMS", "cpu")
import numpy as np, second_fit as SF, rounds.z10 as Z10, rounds.z21 as Z21, rounds.a11 as A11, rounds.a15 as A15
YR = (2022, 2023, 2024); D = SF.D; at = lambda y: SF.row(f"{y}-01-01"); keep = lambda y, n: f"{D}/models/z10a_{'2024-01-01' if y < 2024 else '2026-12-22'}_{n}_{y}-01-01"
def rows(a, b): Z, _ = SF.table(Z10.END); ti = Z["ti"]; return Z, np.where((ti >= a) & (ti < b))[0]
def leaves(j):
    import lightgbm as lgb
    nm, h, y, yrs = j; Z, i = rows(at(y), at(y + 1)); P, _ = Z10.inputs(Z21.GR, Z); L = {k: [] for k in yrs}; M = {k: lgb.Booster(model_file=keep(k, f"{nm}_y{h}") + ".txt") for k in yrs}
    for a in range(0, len(i), 100000): X = Z10.take(P, i[a:a + 100000]).astype(np.float32); [L[k].append(M[k].predict(X, pred_leaf=True, num_threads=1).astype(np.uint8)) for k in yrs]
    return y, i, {k: np.vstack(v) for k, v in L.items()}
def say(tag, ti, f, Y): print(f"{tag:46s} " + " | ".join(f"{y}: " + " ".join("/".join(f"{Z10.worth(ti, f, v, np.isfinite(f) & w):.4f}" for w in ((ti >= at(y)) & (ti < SF.row(f'{y}-07-01')), (ti >= SF.row(f'{y}-07-01')) & (ti < at(y + 1)))) if np.isfinite(f[(ti >= at(y)) & (ti < at(y + 1))]).any() else "    -    " for v in Y.values()) for y in YR), flush=True)
if __name__ == "__main__":
    t = time.time(); what = sys.argv[1]; print("worth over 4, 12, 24 hours, January to June / July to December", flush=True)
    if what == "trees":
        import lightgbm as lgb; from multiprocessing import get_context
        nm, h = sys.argv[2], int(sys.argv[3])
        with get_context("fork").Pool(3) as P: R = P.map(leaves, [(nm, h, y, [k for k in YR if k <= y]) for y in (2024, 2023, 2022)])
        R = {r[0]: r for r in R}; Z, _ = SF.table(Z10.END); i = np.concatenate([R[y][1] for y in YR]); ti = Z["ti"][i]; Y = {k: SF.label(Z, "y", k)[i] for k in (4, 12, 24)}; y = SF.label(Z, "y", h)[i].astype(np.float64); fine = np.isfinite(y); y = np.nan_to_num(y); print("leaves", round(time.time() - t), "s", flush=True)
        for k in YR:
            g = ti >= at(k); L = np.ascontiguousarray(np.vstack([R[q][2][k] for q in YR if q >= k]).T); v = A11.values(lgb.Booster(model_file=keep(k, f"{nm}_y{h}") + ".txt"))
            for w, (eta, pull) in {"as they are": (0., 0), "learning": (1e-5, 0), "learning, pulled back over 12 months": (1e-5, 12)}.items(): f = np.full(len(ti), np.nan); f[g] = A15.online(L, ti[g], y[g], fine[g], v, eta, .1, 0., 1 / (pull * 730) if pull else 0., h, 0, 1, np.zeros(9999))[0]; say(f"January {k}, {w}", ti, f, Y)
    if what == "nets":
        import rounds.a12 as A12
        Z, i = rows(at(2022) - 24 * 3, at(2025)); P, _ = Z10.inputs(Z21.GR, Z); ti = Z["ti"][i]; u, c0, tt, p, C = A12.padded(ti); X0 = np.concatenate([Z10.take(P, i[a:a + 200000]).astype(np.float16) for a in range(0, len(i), 200000)]); Y = {k: SF.label(Z, "y", k)[i] for k in (4, 12, 24)}; YY = np.stack([SF.label(Z, "y", h)[i] for h in SF.HS] + [SF.label(Z, "e", h)[i] for h in SF.HS], 1).astype(np.float32); H = [SF.HS.index(h) for h in (8, 12, 24)]; day = np.array([(24 / h) ** .5 for h in (8, 12, 24)]); print("rows", len(i), round(time.time() - t), "s", flush=True)
        for k in YR:
            N = [dict(np.load(keep(k, n) + ".npz", allow_pickle=True)) for n in (["qmplace_net0", "qmplace_net1", "qmplace_net2", "qmplace_net3"] if k < 2024 else ["qmplace_net0", "qmplace_net1", "qm24place_net2", "qm24place_net3"])]; X = np.zeros((len(u), C, 211), np.float16)
            for a in range(0, len(u), 500): b = min(a + 500, len(u)); r = np.arange(c0[a], c0[b]); X[tt[r], p[r]] = A12.shaped(X0[r].astype(np.float32), c0[a:b + 1] - c0[a], N[0])
            sd = N[0]["sd"]; M = np.zeros((len(u), C), np.float32); M[tt, p] = 1; y = np.zeros((len(u), C, 10), np.float32); y[tt, p] = np.nan_to_num(YY / sd); W = np.zeros_like(y); W[tt, p] = np.isfinite(YY); W *= np.isin(np.arange(10), H); s = int(np.searchsorted(u, at(k))); g = tt >= s; print("inputs", round(time.time() - t), "s", flush=True)
            for w, (lr, pull) in {"as they are": (0., 0), "learning": (1e-4, 0), "learning, pulled back over 12 months": (1e-4, 12)}.items(): O = A12.run(N, X, M, y, W, lr, 1 / (pull * 182.5) if pull else 0., s, lr > 0, 7); f = np.full(len(ti), np.nan); f[g] = np.mean([o[tt[g] - s, p[g]][:, H] for o in O], 0) @ day / 3; say(f"networks of January {k}, {w}", ti, f, Y)
            del X
    print(round(time.time() - t), "s")
