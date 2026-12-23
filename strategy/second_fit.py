"""Fits the second engine's models on everything before each quarter and forecasts the quarter: boosted trees (label y or e, one horizon each) and networks (all horizons and both labels at once).
usage: second_fit.py trees y|e H END FIRST LAST | second_fit.py net SEED END FIRST LAST      -> data/s2_<END>_<name>.npy: forecasts of the move a day, in the coin's usual size (label e: times the share beyond the peers)"""
import os, sys, time
os.environ.setdefault("XLA_FLAGS", "--xla_cpu_multi_thread_eigen=false intra_op_parallelism_threads=1"); os.environ.setdefault("JAX_PLATFORMS", "cpu"); ALL = os.environ.get("UNI") == "all"; os.environ["UNI"] = "all" if ALL else "wide"; PH = os.environ.get("PHASE", "0"); PH = "" if PH == "0" else f"h{PH}"; NAME = ("s2a" if ALL else "s2") + PH
import numpy as np, pandas as pd
D = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data"); T0 = pd.Timestamp("2020-01-01"); HS = (4, 8, 12, 24, 48); OUT = (12, 24, 48); SHARE = 61      # column of "share beyond peers"
TREES = dict(objective="regression", learning_rate=.05, num_leaves=15, min_data_in_leaf=5000, feature_fraction=.5, bagging_fraction=.5, bagging_freq=1, lambda_l2=10., max_bin=63, verbose=-1, seed=1, num_threads=1)
NET = dict(h1=96, h2=48, lr=.002, wd=.01, drop=.2, epochs=6, bs=24, most=2000)
row = lambda d: int((pd.Timestamp(d) - T0).total_seconds() // 3600) - 1
PLAIN = "p" if os.environ.get("PLAIN") else ""      # PLAIN=1: without open interest and accounts, candles and funding only -> data/s2_<END>p_<name>.npy
def table(end): z = np.load(f"{D}/{NAME}_{end}_rows.npz", allow_pickle=True); X = np.load(f"{D}/{NAME}_{end}_X.npy", mmap_mode="r"); return {k: z[k] for k in z.files}, X[:, :SHARE + 1] if PLAIN else X
def label(Z, l, h): return np.clip(Z[f"y{h}"] / (Z["vol"] * h ** .5) if l == "y" else Z[f"e{h}"], -4, 4)
def quarters(first, last): d = list(pd.date_range(first, last, freq="3MS")); d = [x for x in d if x < pd.Timestamp(last)]; return [(a, b) for a, b in zip(d, d[1:] + [None])]
def daily(p, h): return p * (24 / h) ** .5      # over h hours -> a day's rate
def trees(Z, X, l, h, first, last):
    import lightgbm as lgb
    ti, y = Z["ti"], label(Z, l, h); out = np.full(len(ti), np.nan, np.float32)
    for a, b in quarters(first, last): s, e = row(a), row(b) if b is not None else 10 ** 9; tr = np.where((ti < s - h - 2) & np.isfinite(y))[0]; te = np.where((ti >= s) & (ti < e))[0]; m = lgb.train(TREES, lgb.Dataset(np.asarray(X[tr]), y[tr], free_raw_data=True), 200); out[te] = m.predict(np.asarray(X[te]), num_threads=1)
    return daily(out, h)
def knots(X, k=33): return np.nanquantile(X, np.linspace(.002, .998, k), 0).astype(np.float32)
def bell(X, K):      # each input to a normal shape by its place among the knots of the training rows; missing = middle
    from scipy.special import ndtri
    g = ndtri(np.linspace(.002, .998, len(K))).astype(np.float32); o = np.empty(X.shape, np.float32)
    for j in range(X.shape[1]): kj, ix = np.unique(K[:, j], return_index=True); o[:, j] = np.interp(X[:, j], kj, g[ix]) if len(kj) > 1 else 0.
    return np.where(np.isfinite(X), o, 0.).astype(np.float32)
def place(ti, X): r = pd.DataFrame(X).groupby(ti).rank(pct=True).values; return np.nan_to_num((r - .5) * 2).astype(np.float32)      # among the coins of the hour, -1..1; missing = middle
def seat(ti): u, c = np.unique(ti, return_counts=True); return np.repeat(np.arange(len(u)), c), np.arange(len(ti)) - np.repeat(np.r_[0, np.cumsum(c)[:-1]], c), (len(u), c.max())      # rows of an hour stand together: which hour, which place in it
def dense(X, R, i, K, dtype):      # rows i -> [hour, place, inputs], zero where there is no coin; piece by piece, to stay small
    def put(o, t, p, k): o[t[k], p[k]] = np.hstack([bell(np.asarray(X[i[k]]), K), R[i[k]]])
    t, p, n = seat(TI[0][i]); o = np.zeros(n + (X.shape[1] + R.shape[1],), dtype); m = np.zeros(n, np.float32); m[t, p] = 1; [put(o, t, p, slice(k, k + 200000)) for k in range(0, len(i), 200000)]; return t, p, o, m
TI = [None]
def fit_net(X, Y, M, seed, h1, h2, lr, wd, drop, epochs, bs, most):
    import jax, jax.numpy as jnp
    key = jax.random.PRNGKey(seed); k = jax.random.split(key, 3); he = lambda k, a, b, s=1.: jax.random.normal(k, (a, b)) * (2 / a) ** .5 * s; P = dict(a=he(k[0], X.shape[2], h1), ab=jnp.zeros(h1), b=he(k[1], 2 * h1, h2), bb=jnp.zeros(h2), c=he(k[2], h2, Y.shape[2], .1), cb=jnp.zeros(Y.shape[2])); W = (jnp.isfinite(Y) & (M[..., None] > 0)).astype(jnp.float32); Y = jnp.nan_to_num(Y); n = len(X); X = jnp.asarray(X); M = jnp.asarray(M); per = n // bs; steps = min(epochs * per, most)
    def loss(P, i, k, D): X, Y, M, W = D; e = net(P, X[i].astype(jnp.float32), M[i], k, drop) - Y[i]; return (e * e * W[i]).sum() / W[i].sum()      # D is handed over, not built into the compiled program: half the memory
    def one(D, s, a): P, m1, m2, t = s; i, kk = a; g = jax.grad(loss)(P, i, kk, D); t = t + 1; m1 = jax.tree.map(lambda a, b: .9 * a + .1 * b, m1, g); m2 = jax.tree.map(lambda a, b: .999 * a + .001 * b * b, m2, g); c = lr * jnp.minimum(t / 200, 1.) * .5 * (1 + jnp.cos(jnp.pi * t / steps)); P = jax.tree.map(lambda p, a, b: p - c * (a / (1 - .9 ** t) / (jnp.sqrt(b / (1 - .999 ** t)) + 1e-8) + (wd * p if p.ndim == 2 else 0.)), P, m1, m2); return (P, m1, m2, t), 0.
    run = jax.jit(lambda D, s, ix, ks: jax.lax.scan(lambda s, a: one(D, s, a), s, (ix, ks))[0]); z = jax.tree.map(jnp.zeros_like, P); s = (P, z, z, 0.); done = 0
    while done < steps: key, a, b = jax.random.split(key, 3); ix = jax.random.permutation(a, n)[: per * bs].reshape(-1, bs)[: steps - done]; s = run((X, Y, M, W), s, ix, jax.random.split(b, len(ix))); done += len(ix)
    return s[0]
def fit_net_rows(x, t, p, shape, Y, seed, h1, h2, lr, wd, drop, epochs, bs, most):      # the same fit from rows (sorted by hour t, p: the coin's place in its hour) instead of one padded block, each batch put together when it is needed: a fifth of the memory
    import jax, jax.numpy as jnp
    n, N = shape; at = np.searchsorted(t, np.arange(n + 1)); key = jax.random.PRNGKey(seed); k = jax.random.split(key, 3); he = lambda k, a, b, s=1.: jax.random.normal(k, (a, b)) * (2 / a) ** .5 * s; P = dict(a=he(k[0], x.shape[1], h1), ab=jnp.zeros(h1), b=he(k[1], 2 * h1, h2), bb=jnp.zeros(h2), c=he(k[2], h2, Y.shape[1], .1), cb=jnp.zeros(Y.shape[1])); per = n // bs; steps = min(epochs * per, most)
    def loss(P, k, X, Y, M, W): e = net(P, X, M, k, drop) - Y; return (e * e * W).sum() / W.sum()
    @jax.jit
    def one(s, kk, X, Y, M, W): P, m1, m2, t = s; g = jax.grad(loss)(P, kk, X, Y, M, W); t = t + 1; m1 = jax.tree.map(lambda a, b: .9 * a + .1 * b, m1, g); m2 = jax.tree.map(lambda a, b: .999 * a + .001 * b * b, m2, g); c = lr * jnp.minimum(t / 200, 1.) * .5 * (1 + jnp.cos(jnp.pi * t / steps)); P = jax.tree.map(lambda p, a, b: p - c * (a / (1 - .9 ** t) / (jnp.sqrt(b / (1 - .999 ** t)) + 1e-8) + (wd * p if p.ndim == 2 else 0.)), P, m1, m2); return P, m1, m2, t
    def batch(i):
        X = np.zeros((len(i), N, x.shape[1]), np.float32); M = np.zeros((len(i), N), np.float32); Z = np.full((len(i), N, Y.shape[1]), np.nan, np.float32)
        for j, h in enumerate(i): r = slice(at[h], at[h + 1]); X[j, p[r]] = x[r]; M[j, p[r]] = 1; Z[j, p[r]] = Y[r]
        return X, np.nan_to_num(Z), M, (np.isfinite(Z) & (M[..., None] > 0)).astype(np.float32)
    z = jax.tree.map(jnp.zeros_like, P); s = (P, z, z, 0.); done = 0
    while done < steps:
        key, a, b = jax.random.split(key, 3); ix = np.asarray(jax.random.permutation(a, n)[: per * bs].reshape(-1, bs)[: steps - done]); ks = jax.random.split(b, len(ix))
        for i, kk in zip(ix, ks): s = one(s, kk, *batch(i))
        done += len(ix)
    return s[0]
def rows_of(X, R, i, K):      # rows i as fit_net_rows wants them
    t, p, n = seat(TI[0][i]); o = np.empty((len(i), X.shape[1] + R.shape[1]), np.float16)
    for k in range(0, len(i), 200000): q = slice(k, k + 200000); o[q] = np.hstack([bell(np.asarray(X[i[q]]), K), R[i[q]]])
    return t, p, o, n
def net(P, x, m, key=None, drop=0.):      # x [hour, coin, input], m [hour, coin]: every coin sees the mean of the field
    import jax, jax.numpy as jnp
    f = lambda h, k: h if key is None else h * jax.random.bernoulli(k, 1 - drop, h.shape) / (1 - drop); k1, k2 = (None, None) if key is None else jax.random.split(key); h = f(jax.nn.silu(x @ P["a"] + P["ab"]), k1); c = (h * m[..., None]).sum(1, keepdims=True) / jnp.maximum(m.sum(1), 1.)[:, None, None]; h = jnp.concatenate([h, jnp.broadcast_to(c, h.shape)], -1); return f(jax.nn.silu(h @ P["b"] + P["bb"]), k2) @ P["c"] + P["cb"]
def nets(Z, X, seed, first, last, say=True):
    import jax
    t0 = time.time(); ti = TI[0] = Z["ti"]; Y = np.stack([label(Z, "y", h) for h in HS] + [label(Z, "e", h) for h in HS], 1).astype(np.float32); own = [j for j in range(X.shape[1]) if j not in MARKET]; R = np.hstack([place(ti, np.asarray(X[:, own[k:k + 10]])) for k in range(0, len(own), 10)]); out = np.full((len(ti), 2 * len(HS)), np.nan, np.float32); f = jax.jit(net)
    for a, b in quarters(first, last):
        s, e = row(a), row(b) if b is not None else 10 ** 9; tr = np.where(ti < s - 50)[0]; te = np.where((ti >= s) & (ti < e))[0]; K = knots(np.asarray(X[tr[:: max(1, len(tr) // 60000)]])); sd = np.nanstd(Y[tr], 0); t1, p1, x1, m1 = dense(X, R, tr, K, np.float16); y1 = np.full(m1.shape + (Y.shape[1],), np.nan, np.float32); y1[t1, p1] = Y[tr] / sd; P = fit_net(x1, y1, m1, seed, **NET); del x1, y1; t2, p2, x2, m2 = dense(X, R, te, K, np.float32)
        out[te] = np.concatenate([np.asarray(f(P, x2[q:q + 128], m2[q:q + 128])) for q in range(0, len(x2), 128)])[t2, p2] * sd; say and print("  net", seed, a.date(), round(time.time() - t0), "s", flush=True)
    return out
MARKET = [3, 7, 12, 16, 46, 47, 48, 49, 50, 85, 86]      # inputs that are the same for all coins of an hour
if __name__ == "__main__":
    t = time.time(); what = sys.argv[1]
    if what == "trees": l, h, end, first, last = sys.argv[2], int(sys.argv[3]), *sys.argv[4:7]; Z, X = table(end); p = trees(Z, X, l, h, first, last); p = p * np.asarray(X[:, SHARE]) if l == "e" else p; np.save(f"{D}/{NAME}_{end}{PLAIN}_{l}{h}.npy", p.astype(np.float32)); print("trees", l, h, round(time.time() - t), "s", flush=True)
    if what == "net": seed, end, first, last = int(sys.argv[2]), *sys.argv[3:6]; Z, X = table(end); o = nets(Z, X, seed, first, last); s = np.asarray(X[:, SHARE]); p = np.mean([daily(o[:, HS.index(h)], h) for h in OUT] + [daily(o[:, 5 + HS.index(h)], h) * s for h in OUT], 0); np.save(f"{D}/{NAME}_{end}{PLAIN}_net{seed}.npy", p.astype(np.float32)); print("net", seed, round(time.time() - t), "s", flush=True)
