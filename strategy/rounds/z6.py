# fourteenth search, idea 4: a network with memory. The second engine's inputs of the last 72 decisions (12 days) of every coin go through a recurrent layer; all coins of an hour are seen together.
# usage: z6.py look FROM TO SEED [key=value ...]   learned on everything before FROM, read on FROM..TO, against the stored forecasts | z6.py fit NAME SEED FIRST LAST [every=3] ...   -> data/z6_<NAME><SEED>.npy
import os, sys, time
os.environ.setdefault("XLA_FLAGS", "--xla_cpu_multi_thread_eigen=false intra_op_parallelism_threads=1"); os.environ.setdefault("JAX_PLATFORMS", "cpu")
import numpy as np, pandas as pd, second_fit as SF
END = os.environ.get("END", "2024-01-01"); HS, OUT = SF.HS, SF.OUT
P0 = dict(h1=96, h2=64, g=64, h3=48, lr=.002, wd=.01, drop=.2, epochs=8, bs=2, win=72, burn=18, noise=0.)
def world():
    Z, X = SF.table(END); ti, ci = Z["ti"], Z["ci"]; own = [j for j in range(X.shape[1]) if j not in SF.MARKET]; R = np.hstack([SF.place(ti, np.asarray(X[:, own[k:k + 10]])) for k in range(0, len(own), 10)]).astype(np.float16); Y = np.stack([SF.label(Z, "y", h) for h in HS] + [SF.label(Z, "e", h) for h in HS], 1).astype(np.float32); return Z, X, R, Y, (ti + 1) // 4 - 1, ci
def dense(X, R, K, q, ci, i, Q, N):      # rows i -> [step, coin, inputs]
    o = np.zeros((Q, N, X.shape[1] + R.shape[1]), np.float16); m = np.zeros((Q, N), np.bool_)
    for k in range(0, len(i), 100000): j = i[k:k + 100000]; o[q[j], ci[j]] = np.hstack([SF.bell(np.asarray(X[j]), K), R[j]]); m[q[j], ci[j]] = True
    return o, m
def windows(m, a, b, win, burn):      # stretches of `win` steps ending in a..b, scored after `burn`: starts
    s = np.arange(a - burn, b - burn, win - burn); return s
def params(key, F, o, p):
    import jax, jax.numpy as jnp
    k = jax.random.split(key, 9); he = lambda k, a, b, s=1.: jax.random.normal(k, (a, b)) * (2 / a) ** .5 * s; z = jnp.zeros; h1, h2, g, h3 = p["h1"], p["h2"], p["g"], p["h3"]
    return dict(a=he(k[0], F, h1), ab=z(h1), b=he(k[1], 2 * h1, h2), bb=z(h2), wz=he(k[2], h2 + g, g, .7), bz=z(g) - 1., wr=he(k[3], h2 + g, g, .7), br=z(g), wh=he(k[4], h2 + g, g, .7), bh=z(g), c=he(k[5], h2 + g, h3), cb=z(h3), d=he(k[6], h3, o, .1), db=z(o))
def net(P, x, m, key=None, drop=0.):      # x [window, step, coin, input], m [window, step, coin]
    import jax, jax.numpy as jnp
    f = lambda h, k: h if key is None else h * jax.random.bernoulli(k, 1 - drop, h.shape) / (1 - drop); k1, k2, k3 = (None,) * 3 if key is None else jax.random.split(key, 3); mm = m[..., None]
    h = f(jax.nn.silu(x @ P["a"] + P["ab"]), k1); c = (h * mm).sum(2, keepdims=True) / jnp.maximum(m.sum(2), 1.)[:, :, None, None]; h = f(jax.nn.silu(jnp.concatenate([h, jnp.broadcast_to(c, h.shape)], -1) @ P["b"] + P["bb"]), k2)
    def one(s, a): x, m = a; v = jnp.concatenate([x, s], -1); z = jax.nn.sigmoid(v @ P["wz"] + P["bz"]); r = jax.nn.sigmoid(v @ P["wr"] + P["br"]); n = jnp.tanh(jnp.concatenate([x, r * s], -1) @ P["wh"] + P["bh"]); s = jnp.where(m, (1 - z) * s + z * n, s); return s, s
    _, s = jax.lax.scan(one, jnp.zeros((x.shape[0], x.shape[2], P["wz"].shape[1])), (h.swapaxes(0, 1), mm.swapaxes(0, 1) > 0)); s = s.swapaxes(0, 1); return f(jax.nn.silu(jnp.concatenate([h, s], -1) @ P["c"] + P["cb"]), k3) @ P["d"] + P["db"]
def pick(m, s, win):      # coins present in the stretches, rounded up to a multiple of 32
    L = [np.where(m[max(0, a):a + win].any(0))[0] for a in s]; n = max(32, -(-max(len(x) for x in L) // 32) * 32); return L, n
def batch(X, m, Y, s, win, burn, lo=0, hi=10 ** 9):
    L, n = pick(m, s, win); x = np.zeros((len(s), win, n, X.shape[2]), np.float32); mm = np.zeros((len(s), win, n), np.float32); y = np.full((len(s), win, n, Y.shape[2]), np.nan, np.float32) if Y is not None else None
    for j, (a, c) in enumerate(zip(s, L)):
        q0, q1 = max(0, a), min(len(X), a + win); x[j, q0 - a:q1 - a, : len(c)] = X[q0:q1][:, c]; mm[j, q0 - a:q1 - a, : len(c)] = m[q0:q1][:, c]
        if Y is not None: v = Y[q0:q1][:, c].copy(); st = np.arange(q0, q1); v[(st < a + burn) | (st < lo) | (st >= hi)] = np.nan; y[j, q0 - a:q1 - a, : len(c)] = v
    return x, mm, y, L
def fit(X, m, Y, q_end, seed, p, say=False):      # learns from steps before q_end (their labels are finished)
    import jax, jax.numpy as jnp
    key = jax.random.PRNGKey(seed); rg = np.random.default_rng(seed); key, k = jax.random.split(key); P = params(k, X.shape[2], Y.shape[2], p); win, burn, bs = p["win"], p["burn"], p["bs"]; first = np.where(m.any(1))[0][0]; per = (q_end - first) // (win - burn) // bs; steps = max(1, int(per * p["epochs"])); warm = max(20, steps // 10)
    def loss(P, x, m_, y, k): e = net(P, x, m_, k, p["drop"]) - jnp.nan_to_num(y); w = jnp.isfinite(y) * m_[..., None]; return (e * e * w).sum() / w.sum()
    @jax.jit
    def one(P, m1, m2, t, x, m_, y, k): l, g = jax.value_and_grad(loss)(P, x, m_, y, k); t = t + 1; n = jnp.sqrt(sum((v * v).sum() for v in jax.tree.leaves(g))); g = jax.tree.map(lambda v: v * jnp.minimum(1., 1. / (n + 1e-9)), g); m1 = jax.tree.map(lambda a, b: .9 * a + .1 * b, m1, g); m2 = jax.tree.map(lambda a, b: .999 * a + .001 * b * b, m2, g); c = p["lr"] * jnp.minimum(t / warm, 1.) * .5 * (1 + jnp.cos(jnp.pi * t / steps)); P = jax.tree.map(lambda q, a, b: q - c * (a / (1 - .9 ** t) / (jnp.sqrt(b / (1 - .999 ** t)) + 1e-8) + (p["wd"] * q if q.ndim == 2 else 0.)), P, m1, m2); return P, m1, m2, t, l
    z = jax.tree.map(jnp.zeros_like, P); m1, m2, t = z, z, 0.; done = 0; ls = []; t0 = time.time()
    while done < steps:
        off = rg.integers(0, win - burn); s = first + off - burn + (win - burn) * rg.permutation((q_end - first) // (win - burn))
        for j in range(0, len(s) - bs + 1, bs):
            x, mm, y, _ = batch(X, m, Y, s[j:j + bs], win, burn, 0, q_end); key, k = jax.random.split(key); P, m1, m2, t, l = one(P, m1, m2, t, x, mm, y, k); ls.append(float(l)); done += 1
            if done >= steps: break
        say and print(f"   step {done} of {steps}, loss {np.mean(ls[-len(s) // bs:]):.4f}, {time.time() - t0:.0f} s", flush=True)
    return P
def read(P, X, m, a, b, p, n_out):      # forecasts for steps a..b
    import jax
    win, burn = p["win"], p["burn"]; f = jax.jit(net); o = np.full((len(X), X.shape[1], n_out), np.nan, np.float32)
    for s in range(a - burn, b - burn, win - burn): x, mm, _, L = batch(X, m, None, [s], win, burn); r = np.asarray(f(P, x, mm))[0]; q0, q1 = s + burn, min(b, s + win, len(X)); o[q0:q1, L[0]] = r[q0 - s:q1 - s][:, : len(L[0])]
    return o
def mean(out, Z, X): s = np.asarray(X[:, SF.SHARE]); return np.mean([SF.daily(out[:, HS.index(h)], h) for h in OUT] + [SF.daily(out[:, 5 + HS.index(h)], h) * s for h in OUT], 0)
def go(Z, X, R, Y, q, ci, first, last, seed, p, every=3, say=False):
    Q, N = int(q.max()) + 1, len(Z["syms"]); out = np.full((len(q), Y.shape[1]), np.nan, np.float32); step = lambda d: (SF.row(d) + 1) // 4 - 1; days = [d for d in pd.date_range(first, last, freq=f"{every}MS") if d < pd.Timestamp(last)]; t0 = time.time()
    for j, d in enumerate(days):
        a = step(d); b = min(step(days[j + 1]) if j + 1 < len(days) else step(last), Q); qe = a - 13; tr = np.where(q < qe)[0]; use = np.where(q < b)[0]; K = SF.knots(np.asarray(X[tr[:: max(1, len(tr) // 60000)]])); sd = np.nanstd(Y[tr], 0); D, m = dense(X, R, K, q, ci, use, b, N); y = np.full((b, N, Y.shape[1]), np.nan, np.float32); y[q[tr], ci[tr]] = Y[tr] / sd; P = fit(D, m, y, qe, seed, p, say); o = read(P, D, m, a, b, p, Y.shape[1]); te = np.where((q >= a) & (q < b))[0]; out[te] = o[q[te], ci[te]] * sd; print("  memory", seed, str(d.date()), round(time.time() - t0), "s", flush=True)
    return out
def ic(ti, p, y, U=None): k = np.isfinite(p) & np.isfinite(y) if U is None else np.isfinite(p) & np.isfinite(y) & U; d = pd.DataFrame(dict(t=ti[k], a=pd.Series(p[k]).groupby(ti[k]).rank(pct=True).values, b=pd.Series(y[k]).groupby(ti[k]).rank(pct=True).values)); d["a"] -= d.groupby("t").a.transform("mean"); d["b"] -= d.groupby("t").b.transform("mean"); g = d.assign(ab=d.a * d.b, aa=d.a ** 2, bb=d.b ** 2).groupby("t")[["ab", "aa", "bb"]].sum(); return (g.ab / np.sqrt(g.aa * g.bb)).mean()
if __name__ == "__main__":
    kv = {a.split("=")[0]: (float(a.split("=")[1]) if "." in a else int(a.split("=")[1])) for a in sys.argv if "=" in a}; every = kv.pop("every", 3); p = {**P0, **kv}; t = time.time(); W = world(); Z, X, R, Y, q, ci = W
    if sys.argv[1] == "look":
        a, b, seed = sys.argv[2], sys.argv[3], int(sys.argv[4]); out = go(*W, a, b, seed, p, 12, True); f = mean(out, Z, X); k = np.isfinite(f); g = lambda L_: np.mean([np.load(f"{SF.D}/s2_{END}_{n}.npy") for n in L_], 0); tr, ne = g(("y12", "y24", "y48", "e12", "e24", "e48")), g(("net0", "net1", "net2", "net3")); n0 = g(("net0",)); big = Z["cost"] < 5.5e-4 + 3e-4 * 10 ** .5
        S = {"trees": tr, "one net": n0, "four nets": ne, "trees + nets": .5 * tr + .5 * ne, "memory": f, "nets + memory": .5 * ne + .5 * f, "trees + nets + memory": (tr + ne + f) / 3}; print(f"{a}..{b} seed {seed} {kv}: rank corr with 12, 24, 48 h (100 most traded; all) | " + " | ".join(f"{n} " + " ".join(f"{ic(Z['ti'][k], v[k], Y[k, HS.index(h)], big[k]):.4f}" for h in (12, 24, 48)) + "; " + " ".join(f"{ic(Z['ti'][k], v[k], Y[k, HS.index(h)]):.4f}" for h in (12, 24, 48)) for n, v in S.items()), f"| likeness memory-net {np.corrcoef(f[k], ne[k])[0, 1]:.2f}, memory-trees {np.corrcoef(f[k], tr[k])[0, 1]:.2f} | {time.time() - t:.0f} s", flush=True)
    else: nm, seed, a, b = sys.argv[2], int(sys.argv[3]), sys.argv[4], sys.argv[5]; out = go(*W, a, b, seed, p, every); np.save(f"{SF.D}/z6_{END}_{nm}{seed}.npy", mean(out, Z, X).astype(np.float32)); print(nm, seed, round(time.time() - t), "s", flush=True)
