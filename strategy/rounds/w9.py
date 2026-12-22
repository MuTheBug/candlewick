# eleventh search, step 5: a small neural network on the same inputs, all horizons at once, fitted for each quarter on everything before it. usage: w9.py NAME GROUPS [key=value ...]
import os, sys, time
os.environ.setdefault("XLA_FLAGS", "--xla_cpu_multi_thread_eigen=false intra_op_parallelism_threads=1"); os.environ.setdefault("JAX_PLATFORMS", "cpu")
import numpy as np, pandas as pd, jax, jax.numpy as jnp, tails as TL
from rounds.w2 import D, A, B, table, daily, ic
from rounds.w7 import inputs
from engine2 import TAG
HS = (4, 8, 12, 24, 48)
def knots(X, k=33): q = np.linspace(.002, .998, k); return np.nanquantile(X[:: max(1, len(X) // 60000)], q, 0).astype(np.float32)
def bell(X, K):      # each input to a normal shape by its place among the knots of the training rows; missing = middle
    from scipy.special import ndtri
    g = ndtri(np.linspace(.002, .998, len(K))).astype(np.float32); o = np.empty(X.shape, np.float32)
    for j in range(X.shape[1]): kj, ix = np.unique(K[:, j], return_index=True); o[:, j] = np.interp(X[:, j], kj, g[ix]) if len(kj) > 1 else 0.
    return np.where(np.isfinite(X), o, 0.).astype(np.float32)
def init(key, sizes): ks = jax.random.split(key, len(sizes)); return [(jax.random.normal(k, (a, b)) * (2 / a) ** .5 * (1. if i < len(sizes) - 2 else .1), jnp.zeros(b)) for i, (k, a, b) in enumerate(zip(ks, sizes[:-1], sizes[1:]))]
def net(P, x, key=None, drop=0.):
    for i, (w, b) in enumerate(P):
        x = x @ w + b
        if i < len(P) - 1:
            x = jax.nn.silu(x)
            if key is not None and drop > 0: key, k = jax.random.split(key); m = jax.random.bernoulli(k, 1 - drop, x.shape); x = x * m / (1 - drop)
    return x
def fit(X, Y, seed, epochs, hidden, lr, wd, drop, noise=0., bs=2048):
    key = jax.random.PRNGKey(seed); P = init(key, [X.shape[1], *hidden, Y.shape[1]]); M = jnp.isfinite(Y).astype(jnp.float32); Y = jnp.nan_to_num(Y); X = jnp.asarray(X); n = len(X); steps = epochs * (n // bs)
    def loss(P, x, y, m, k): e = net(P, x, k, drop) - y; return (e * e * m).sum() / m.sum()
    zero = jax.tree.map(jnp.zeros_like, P)
    @jax.jit
    def epoch(state, k):
        k, kp = jax.random.split(k); ix = jax.random.permutation(kp, n)[: n // bs * bs].reshape(-1, bs)
        def one(s, a):
            P, m1, m2, t = s; i, kk = a; g = jax.grad(loss)(P, X[i], Y[i], M[i], kk); t = t + 1; m1 = jax.tree.map(lambda a, b: .9 * a + .1 * b, m1, g); m2 = jax.tree.map(lambda a, b: .999 * a + .001 * b * b, m2, g); c = lr * .5 * (1 + jnp.cos(jnp.pi * t / steps)); P = jax.tree.map(lambda p, a, b: p - c * (a / (1 - .9 ** t) / (jnp.sqrt(b / (1 - .999 ** t)) + 1e-8) + (wd * p if p.ndim == 2 else 0.)), P, m1, m2); return (P, m1, m2, t), 0.
        return jax.lax.scan(one, state, (ix, jax.random.split(k, len(ix))))[0]
    s = (P, zero, zero, 0.)
    for e in range(epochs): key, k = jax.random.split(key); s = epoch(s, k)
    return s[0]
if __name__ == "__main__":
    t0 = time.time(); nm, gr = sys.argv[1], sys.argv[2]; o = {a.split("=")[0]: a.split("=")[1] for a in sys.argv[3:]}; seeds, epochs, hidden, lr, wd, drop = int(o.get("seeds", 3)), int(o.get("epochs", 8)), [int(x) for x in o.get("hidden", "64,32").split(",")], float(o.get("lr", .002)), float(o.get("wd", .01)), float(o.get("drop", .2))
    Z = table(); k = (Z["ti"] + 1) % 4 == 0; N = len(k); Z = {q: (v[k] if len(v) == N else v) for q, v in Z.items()}; X = np.asarray(inputs(gr)[0][k]); ti = Z["ti"]; Y = np.stack([np.clip(Z[f"y{h}"] / (Z["vol"] * h ** .5), -4, 4) for h in HS], 1).astype(np.float32); out = np.full((len(ti), len(HS)), np.nan, np.float32); hr = lambda d: int((d - TL.T0).total_seconds() // 3600) - 1; days = pd.date_range(A, B, freq="3MS")[:-1]; f = jax.jit(net)
    for d in days:
        s, e = hr(d), hr(d + pd.DateOffset(months=3)) if d != days[-1] else 10 ** 9; tr = np.where(ti < s - 50)[0]; te = np.where((ti >= s) & (ti < e))[0]; K = knots(X[tr]); a, b = bell(X[tr], K), bell(X[te], K); sd = np.nanstd(Y[tr], 0); out[te] = np.mean([np.asarray(f(fit(a, Y[tr] / sd, j, epochs, hidden, lr, wd, drop), b)) for j in range(seeds)], 0) * sd
    for i, h in enumerate(HS): q = np.full(N, np.nan, np.float32); q[k] = daily(out[:, i], h); np.save(f"{D}/w2_{nm}_{h}{TAG}.npy", q); print(f"{nm} {h:2d} h, {X.shape[1]} inputs, IC over 4, 8, 12, 24, 48 h: " + " ".join(f"{ic(Z, out[:, i], x):.4f}" for x in HS), round(time.time() - t0), "s", flush=True)
