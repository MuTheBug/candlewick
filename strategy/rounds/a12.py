# sixteenth search: the networks learning as they go. The networks of a January stay in use all year; every four hours one small step of plain gradient descent on the hour whose outcomes have just become known (52 hours before). The same is done with the leaves of the trees in a11.py.
# usage: UNI=all [DATA=data/new END=2026-12-22] a12.py inputs YEAR (what the networks read, once -> data/a12_YEAR.npz) | look YEAR STEP,STEP,...   STEP: size of a step[:months of pull back], a in front: as in Adam, au: that, on the outcomes over 8, 12 and 24 hours only (the ones that are used), 26 hours late instead of 50
import os, sys, time; os.environ.setdefault("UNI", "all"); os.environ.setdefault("XLA_FLAGS", "--xla_cpu_multi_thread_eigen=false intra_op_parallelism_threads=1"); os.environ.setdefault("JAX_PLATFORMS", "cpu")
import numpy as np, pandas as pd, second_fit as SF, rounds.z10 as Z10
END, D = Z10.END, SF.D; NETS = ["qmplace_net0", "qmplace_net1", "qmplace_net2", "qmplace_net3"] if END == "2024-01-01" else ["qmplace_net0", "qmplace_net1", "qm24place_net2", "qm24place_net3"]; KEYS = ("a", "ab", "b", "bb", "c", "cb"); LATE = 13; F = lambda yr: f"{D}/a12_{yr}.npz"
def load(n, day): return dict(np.load(f"{Z10.KEEP(n)}_{day}.npz", allow_pickle=True))
def shaped(X, at, N0): import rounds.z43 as Z43; s = N0["same"]; return np.hstack([SF.bell(X[:, s], N0["knots"]), Z43.places(X[:, ~s].astype(np.float32), at)]).astype(np.float32)
def padded(ti): u, c = np.unique(ti, return_index=True); at = np.r_[c, len(ti)]; t = np.repeat(np.arange(len(u)), np.diff(at)); return u, at, t, np.arange(len(ti)) - at[t], np.diff(at).max()
def run(nets, X, M, Y, W, lr, back, start, adam=False, LATE=LATE):      # X [hour, coin, reading], Y, W [hour, coin, 10] (in the networks' units); from hour `start` on: a step on hour t - LATE, then the forecast of hour t
    import jax, jax.numpy as jnp
    f = lambda P, x, m: SF.net(P, x[None], m[None])[0]
    def loss(P, x, m, y, w): e = (f(P, x, m) - y) * w; return (e * e).sum() / jnp.maximum(w.sum(), 1.)
    g = jax.grad(loss); O = []; A = tuple(jnp.asarray(v) for v in (X, M, Y, W))
    def go(P0, T, A):      # the tables are handed over, not built into the program
        X, M, Y, W = A
        def two(S_, t):      # steps as in Adam: each weight's step measured by its usual gradient
            P, m1, m2, k = S_; u = t - LATE; d = g(P, X[u].astype(jnp.float32), M[u], Y[u], W[u]); k = k + 1; m1 = jax.tree.map(lambda a, b: .9 * a + .1 * b, m1, d); m2 = jax.tree.map(lambda a, b: .999 * a + .001 * b * b, m2, d); P = jax.tree.map(lambda p, a, b, p0: p - lr * jnp.minimum(k / 100, 1.) * (a / (1 - .9 ** k)) / (jnp.sqrt(b / (1 - .999 ** k)) + 1e-8) - back * (p - p0), P, m1, m2, P0); return (P, m1, m2, k), f(P, X[t].astype(jnp.float32), M[t])
        def one(P, t):
            u = t - LATE; d = g(P, X[u].astype(jnp.float32), M[u], Y[u], W[u]) if lr else P; P = jax.tree.map(lambda p, q, p0: p - lr * q - back * (p - p0), P, d, P0) if lr else P; return P, f(P, X[t].astype(jnp.float32), M[t])
        z = jax.tree.map(jnp.zeros_like, P0); return jax.lax.scan(two, (P0, z, z, 0.), T)[1] if adam else jax.lax.scan(one, P0, T)[1]
    go = jax.jit(go)
    for n in nets: O.append(np.asarray(go({k: jnp.asarray(n[k]) for k in KEYS}, jnp.arange(start, len(X)), A)) * n["sd"])
    return O
if __name__ == "__main__":
    t0 = time.time(); what, yr = sys.argv[1], int(sys.argv[2]); d = f"{yr}-01-01"
    if what == "inputs":
        import rounds.z21 as Z21
        Z, _ = SF.table(END); P, _ = Z10.inputs(Z21.GR, Z); ti = Z["ti"]; i = np.where((ti >= SF.row(d) - 24 * 8) & (ti < SF.row(f"{yr + 1}-01-01")))[0]; X = Z10.take(P, i).astype(np.float32); u, at, t, p, C = padded(ti[i]); x = shaped(X, at, load(NETS[0], d)); fresh = np.full((len(i), 3), np.nan, np.float32); H = [SF.HS.index(h) for h in (8, 12, 24)]
        for m in NETS[1:]: assert (load(m, d)["same"] == load(NETS[0], d)["same"]).all() and (load(m, d)["knots"] == load(NETS[0], d)["knots"]).all()
        Q = np.load(f"{D}/z10a_{END}_{NETS[0]}_outs.npy", mmap_mode="r"); fresh = np.mean([np.asarray(np.load(f"{D}/z10a_{END}_{m}_outs.npy", mmap_mode="r")[i])[:, H].astype(np.float32) for m in NETS], 0); np.savez(F(yr), i=i, ti=ti[i], x=x.astype(np.float16), fresh=fresh, Y=np.stack([SF.label(Z, "y", h)[i] for h in SF.HS] + [SF.label(Z, "e", h)[i] for h in SF.HS], 1).astype(np.float32)); print(yr, x.shape, "coins at most", C, round(time.time() - t0), "s", flush=True)
    if what == "look":
        z = np.load(F(yr)); ti = z["ti"]; u, at, t, p, C = padded(ti); nets = [load(m, d) for m in NETS]; sd = nets[0]["sd"]; assert all((n["sd"] == sd).all() for n in nets); X = np.zeros((len(u), C, 211), np.float16); X[t, p] = z["x"]; M = np.zeros((len(u), C), np.float32); M[t, p] = 1; Y = np.zeros((len(u), C, 10), np.float32); Y[t, p] = np.nan_to_num(z["Y"] / sd); W = np.zeros_like(Y); W[t, p] = np.isfinite(z["Y"]); start = int(np.searchsorted(u, SF.row(d))); g = t >= start; H = [SF.HS.index(h) for h in (8, 12, 24)]; L = {h: z["Y"][:, SF.HS.index(h)] for h in (4, 12, 24)}; h1 = ti < SF.row(f"{yr}-07-01"); day = np.array([(24 / h) ** .5 for h in (8, 12, 24)]); R = {"anew every month": z["fresh"] @ day / 3}
        say = lambda k, q: print(f"{yr} {k:18s} worth over 4, 12, 24 h: " + " ".join("/".join(f"{Z10.worth(ti, q, v, g & w):.4f}" for w in (h1, ~h1)) for v in L.values()) + f" | slope {np.nansum(q[g] * L[12][g]) / np.nansum(q[g] ** 2):.2f}", flush=True); say("anew every month", R["anew every month"])
        for s in sys.argv[3].split(","):
            lr, mo = (float(v) for v in (s.lstrip("au") + ":0").split(":")[:2]); u_ = "u" in s; V = W * np.isin(np.arange(10), H) if u_ else W; O = run(nets, X, M, Y, V, lr, 1 / (mo * 182.5) if mo else 0., start, s[0] == "a", 7 if u_ else LATE); q = np.full(len(ti), np.nan); q[g] = np.mean([o[t[g] - start, p[g]][:, H] for o in O], 0) @ day / 3; say("of January" if lr == 0 else f"steps {s}", q)
    print(round(time.time() - t0), "s")
