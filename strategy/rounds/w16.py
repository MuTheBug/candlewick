# eleventh search, step 5: a network that sees all coins of the hour together: every coin's inputs, their mean over the field, all horizons and both labels at once.
# usage: w16.py NAME GROUPS [seeds=2 epochs=8 h1=96 h2=48 lr=.002 wd=.01 drop=.2 ranks=1 pool=1]   -> data/w2_<NAME>y_<H>.npy, w2_<e>...
import os, sys, time
os.environ.setdefault("XLA_FLAGS", "--xla_cpu_multi_thread_eigen=false intra_op_parallelism_threads=1"); os.environ.setdefault("JAX_PLATFORMS", "cpu")
import numpy as np, pandas as pd, jax, jax.numpy as jnp, tails as TL
from rounds.w2 import D, A, B, table, daily, ic
from rounds.w7 import inputs
from rounds.w9 import knots, bell
from engine2 import TAG
HS = (4, 8, 12, 24, 48)
def dense(ti, x):      # rows -> [time, place, ...] padded; rows of a time stand together
    u, a, c = np.unique(ti, return_index=True, return_counts=True); n = c.max(); pos = np.arange(len(ti)) - np.repeat(a, c); t = np.repeat(np.arange(len(u)), c); o = np.full((len(u), n) + x.shape[1:], np.nan, np.float32); o[t, pos] = x; return u, t, pos, o
def init(key, F, h1, h2, K, pool):
    k = jax.random.split(key, 3); he = lambda k, a, b, s=1.: jax.random.normal(k, (a, b)) * (2 / a) ** .5 * s; m = h1 * (2 if pool else 1); return dict(a=he(k[0], F, h1), ab=jnp.zeros(h1), b=he(k[1], m, h2), bb=jnp.zeros(h2), c=he(k[2], h2, K, .1), cb=jnp.zeros(K))
def net(P, x, m, key=None, drop=0., pool=True):      # x [time, coin, input], m [time, coin]
    f = lambda h, k: h if key is None or drop <= 0 else h * jax.random.bernoulli(k, 1 - drop, h.shape) / (1 - drop); k1, k2 = (None, None) if key is None else jax.random.split(key)
    h = f(jax.nn.silu(x @ P["a"] + P["ab"]), k1)
    if pool: c = (h * m[..., None]).sum(1, keepdims=True) / jnp.maximum(m.sum(1), 1.)[:, None, None]; h = jnp.concatenate([h, jnp.broadcast_to(c, h.shape)], -1)
    return f(jax.nn.silu(h @ P["b"] + P["bb"]), k2) @ P["c"] + P["cb"]
def fit(X, Y, M, seed, epochs, h1, h2, lr, wd, drop, pool, bs=24):
    key = jax.random.PRNGKey(seed); P = init(key, X.shape[2], h1, h2, Y.shape[2], pool); W = (jnp.isfinite(Y) & (M[..., None] > 0)).astype(jnp.float32); Y = jnp.nan_to_num(Y); X = jnp.asarray(X); M = jnp.asarray(M); n = len(X); steps = epochs * (n // bs)
    def loss(P, i, k): e = net(P, X[i], M[i], k, drop, pool) - Y[i]; return (e * e * W[i]).sum() / W[i].sum()
    @jax.jit
    def epoch(s, k):
        k, kp = jax.random.split(k); ix = jax.random.permutation(kp, n)[: n // bs * bs].reshape(-1, bs)
        def one(s, a):
            P, m1, m2, t = s; i, kk = a; g = jax.grad(loss)(P, i, kk); t = t + 1; m1 = jax.tree.map(lambda a, b: .9 * a + .1 * b, m1, g); m2 = jax.tree.map(lambda a, b: .999 * a + .001 * b * b, m2, g); c = lr * jnp.minimum(t / 200, 1.) * .5 * (1 + jnp.cos(jnp.pi * t / steps)); P = jax.tree.map(lambda p, a, b: p - c * (a / (1 - .9 ** t) / (jnp.sqrt(b / (1 - .999 ** t)) + 1e-8) + (wd * p if p.ndim == 2 else 0.)), P, m1, m2); return (P, m1, m2, t), 0.
        return jax.lax.scan(one, s, (ix, jax.random.split(k, len(ix))))[0]
    z = jax.tree.map(jnp.zeros_like, P); s = (P, z, z, 0.)
    for e in range(epochs): key, k = jax.random.split(key); s = epoch(s, k)
    return s[0]
def ranks(ti, X):      # place among the coins of the hour, -1..1; missing = middle
    f = pd.DataFrame(X); g = f.groupby(ti); r = g.rank(pct=True); return np.nan_to_num((r.values - .5) * 2).astype(np.float32)
if __name__ == "__main__":
    t0 = time.time(); nm, gr = sys.argv[1], sys.argv[2]; o = {a.split("=")[0]: float(a.split("=")[1]) for a in sys.argv[3:]}; g = lambda k, d: type(d)(o.get(k, d)); seeds, epochs, h1, h2, lr, wd, drop, rk, pool, first = g("seeds", 2), g("epochs", 8), g("h1", 96), g("h2", 48), g("lr", .002), g("wd", .01), g("drop", .2), g("ranks", 1), g("pool", 1), g("first", 0)
    Z = table(); k = (Z["ti"] + 1) % 4 == 0; N = len(k); Z = {q: (v[k] if len(v) == N else v) for q, v in Z.items()}; E = np.load(f"{D}/w10_{B}{TAG}.npz"); X, names = inputs(gr); X = np.asarray(X[k]); ti = Z["ti"]; Y = np.stack([np.clip(Z[f"y{h}"] / (Z["vol"] * h ** .5), -4, 4) for h in HS] + [np.clip(E[f"e{h}"][k], -4, 4) for h in HS], 1).astype(np.float32)
    own = [j for j in range(X.shape[1]) if np.nanstd(X[:, j] - pd.Series(X[:, j]).groupby(ti).transform("mean").values) > 1e-6 * (np.nanstd(X[:, j]) + 1e-12)]; R = ranks(ti, X[:, own]) if rk else None; out = np.full(Y.shape, np.nan, np.float32); hr = lambda d: int((d - TL.T0).total_seconds() // 3600) - 1; days = pd.date_range(A, B, freq="3MS")[:-1]; f = jax.jit(net, static_argnames=("pool",)); print("inputs", X.shape[1], "+ places", len(own) if rk else 0, flush=True)
    for d in days:
        s, e = hr(d), hr(d + pd.DateOffset(months=3)) if d != days[-1] else 10 ** 9; tr = np.where(ti < s - 50)[0]; te = np.where((ti >= s) & (ti < e))[0]; K = knots(X[tr]); mk = lambda i: np.hstack([bell(X[i], K)] + ([R[i]] if rk else [])); sd = np.nanstd(Y[tr], 0); _, t1, p1, x1 = dense(ti[tr], mk(tr)); _, _, _, y1 = dense(ti[tr], Y[tr] / sd); m1 = np.isfinite(x1[..., 0]).astype(np.float32); x1 = np.nan_to_num(x1); _, t2, p2, x2 = dense(ti[te], mk(te)); m2 = np.isfinite(x2[..., 0]).astype(np.float32); x2 = np.nan_to_num(x2)
        for j in range(first, first + seeds): P = fit(x1, y1, m1, j, epochs, h1, h2, lr, wd, drop, bool(pool)); q = np.concatenate([np.asarray(f(P, x2[a:a + 128], m2[a:a + 128], pool=bool(pool))) for a in range(0, len(x2), 128)]); out[te] = np.nan_to_num(out[te]) + q[t2, p2] * sd / seeds
        print(d.date(), round(time.time() - t0), "s", flush=True) if d == days[0] else None
    for i, h in enumerate(HS):
        for l, c in (("y", i), ("e", i + len(HS))): q = np.full(N, np.nan, np.float32); q[k] = daily(out[:, c], h); np.save(f"{D}/w2_{'e' if l == 'e' else 'n'}{nm}_{h}{TAG}.npy", q); (print(f"{nm} {l}{h}: IC over 4, 8, 12, 24, 48 h: " + " ".join(f"{ic(Z, out[:, c], x):.4f}" for x in HS), round(time.time() - t0), "s", flush=True) if h in (12, 24) else None)
