"""The second engine's models for the app: fitted on every outcome known at the end of the data, written as one small file of plain numbers (read by src/auto/learned.cpp). PLAIN=1: the ones without open interest and accounts, to fall back on.
usage: learn2.py fit END trees y|e H | learn2.py fit END net SEED      -> data/s2_<END>[p]_final_<name>.txt|.npz (run them side by side, 4 at most)
       learn2.py write END OUT | learn2.py embed IN OUT NAME      FROM=2026-10-01: only what was known then"""
import os, sys, struct, time, zlib
import numpy as np, pandas as pd, second_fit as SF, learn as L
D, FROM = SF.D, os.environ.get("FROM", ""); TREES = [(l, h) for h in SF.OUT for l in "ye"]; NETS = range(4); name = lambda end, x: f"{D}/s2_{end}{SF.PLAIN}_final{FROM.replace('-', '')}_{x}"
def edge(Z): return SF.row(FROM) if FROM else int(Z["ti"].max()) + 1      # the first decision it may not learn from
def fit_trees(end, l, h): import lightgbm as lgb; Z, X = SF.table(end); y = SF.label(Z, l, h); tr = np.where((Z["ti"] < edge(Z) - h - 2) & np.isfinite(y))[0]; t = time.time(); lgb.train(SF.TREES, lgb.Dataset(np.asarray(X[tr]), y[tr], free_raw_data=True), 200).save_model(name(end, f"{l}{h}.txt")); print("trees", l, h, len(tr), "rows", round(time.time() - t), "s", flush=True)
def fit_net(end, seed):      # as second_fit.nets, one fit on everything
    t = time.time(); Z, X = SF.table(end); ti = SF.TI[0] = Z["ti"]; Y = np.stack([SF.label(Z, "y", h) for h in SF.HS] + [SF.label(Z, "e", h) for h in SF.HS], 1).astype(np.float32); own = [j for j in range(X.shape[1]) if j not in SF.MARKET]; tr = np.where(ti < edge(Z) - 50)[0]; R = np.hstack([SF.place(ti, np.asarray(X[:, own[k:k + 10]])) for k in range(0, len(own), 10)]); K = SF.knots(np.asarray(X[tr[:: max(1, len(tr) // 60000)]])); sd = np.nanstd(Y[tr], 0)
    t1, p1, x1, m1 = SF.dense(X, R, tr, K, np.float16); del R; y1 = np.full(m1.shape + (Y.shape[1],), np.nan, np.float32); y1[t1, p1] = Y[tr] / sd; P = SF.fit_net(x1, y1, m1, seed, **SF.NET); np.savez(name(end, f"net{seed}.npz"), K=K, sd=sd, own=np.array(own), **{k: np.asarray(v) for k, v in P.items()}); print("net", seed, len(tr), "rows", round(time.time() - t), "s", flush=True)
def bell(x, K): x = np.asarray(x); return np.where(np.isfinite(x), SF.bell(x, K), np.nan)      # as the networks see it, but missing stays missing
def usual(Z, X, K, since="2022-01-01"):      # of the inputs on open interest and accounts, in the networks' normal shape: the lowest and highest median and 10-90% spread of a quarter
    a = SF.SHARE + 1; k = np.where(Z["ti"] >= SF.row(since))[0][::5]; b = bell(X[k][:, a:], K[:, a:]); t = SF.T0 + pd.to_timedelta(Z["ti"][k] + 1, unit="h"); g = pd.DataFrame(b).groupby(np.asarray(t.year * 4 + (t.month - 1) // 3)); m, w = g.median().values, (g.quantile(.9) - g.quantile(.1)).values; return np.stack([m.min(0), m.max(0), w.min(0), w.max(0)])
def write(end, out):
    import lightgbm as lgb
    from scipy.special import ndtri
    Z, X = SF.table(end); names = [str(n) for n in Z["names"]][:X.shape[1]]; o = bytearray(b"CWSECND1"); to = int((SF.T0 + pd.Timedelta(hours=edge(Z))).timestamp()); o += struct.pack("<qII", to, len(names), SF.SHARE)
    for n in names: o += struct.pack("<B", len(n)) + n.encode()
    o += struct.pack("<I", len(TREES))
    for l, h in TREES:
        T = lgb.Booster(model_file=name(end, f"{l}{h}.txt")).dump_model()["tree_info"]; o += struct.pack("<IdI", l == "e", (24 / h) ** .5 / len(TREES), len(T))
        for t in T: o += L.packed(t)
    N = [np.load(name(end, f"net{s}.npz")) for s in NETS]; K, own, sd = N[0]["K"], N[0]["own"], N[0]["sd"]; assert all((n["K"] == K).all() and (n["sd"] == sd).all() for n in N); g = ndtri(np.linspace(.002, .998, len(K))).astype(np.float32); o += struct.pack("<IIII", len(N), len(own), *N[0]["b"].shape)
    for j in range(len(names)): kj, ix = np.unique(K[:, j], return_index=True); o += struct.pack("<I", len(kj)) + kj.astype("<f4").tobytes() + g[ix].astype("<f4").tobytes()
    o += bytes(own.astype(np.uint8)); f = np.array([[(24 / h) ** .5 * sd[(5 if l == "e" else 0) + SF.HS.index(h)] / 6 for h in SF.OUT] for l in "ye"])      # the six outputs that count, already put together: the move, and the move beyond the peers
    for n in N:
        c, cb = ([np.stack([sum(n[k][..., (5 if l else 0) + SF.HS.index(h)].astype(float) * f[l, q] for q, h in enumerate(SF.OUT)) for l in (0, 1)], -1) for k in ("c", "cb")])
        for x in (n["a"], n["ab"], n["b"], n["bb"], c, cb): o += np.asarray(x).astype("<f4").tobytes()
    b = usual(Z, X, K) if X.shape[1] > SF.SHARE + 1 else np.zeros((4, 0)); o += struct.pack("<I", b.shape[1]) + b.astype("<f4").tobytes()
    o += struct.pack("<I", zlib.crc32(bytes(o))); open(out, "wb").write(o); print(out, len(o), "bytes, learned to", pd.Timestamp(to, unit="s"), len(names), "inputs"); return read(out)
def read(path):
    b = open(path, "rb").read(); assert b[:8] == b"CWSECND1" and struct.unpack("<I", b[-4:])[0] == zlib.crc32(b[:-4]); at = 8; to, ni, share = struct.unpack_from("<qII", b, at); at += 16; names = []
    for _ in range(ni): k = b[at]; names.append(b[at + 1:at + 1 + k].decode()); at += 1 + k
    nm, = struct.unpack_from("<I", b, at); at += 4; M = []
    for _ in range(nm): e, f, nt = struct.unpack_from("<IdI", b, at); at += 16; T, at = L.unpacked(b, at, nt); M.append((e, f, T))
    nn, no, h1x2, h2 = struct.unpack_from("<IIII", b, at); at += 16; Q = []
    def take(*s): nonlocal at; k = int(np.prod(s)); x = np.frombuffer(b, "<f4", k, at).reshape(s); at += 4 * k; return x
    for _ in range(ni): k, = struct.unpack_from("<I", b, at); at += 4; Q.append((take(k), take(k)))
    own = np.frombuffer(b, "u1", no, at).astype(int); at += no; h1 = h1x2 // 2; N = [dict(a=take(ni + no, h1), ab=take(h1), b=take(h1x2, h2), bb=take(h2), c=take(h2, 2), cb=take(2)) for _ in range(nn)]; nb, = struct.unpack_from("<I", b, at); at += 4; usual = take(4, nb); assert at == len(b) - 4; return dict(to=to, names=names, share=share, models=M, knots=Q, own=own, nets=N, usual=usual)
def shape(F, X, js): return np.stack([np.where(np.isfinite(X[:, j]), np.interp(X[:, j], *F["knots"][j]) if len(F["knots"][j][0]) > 1 else 0., np.nan) for j in js], 1)
def predict(F, X, ti, parts=False):      # X: rows of whole decisions (every coin that was one of the 200 then)
    s = X[:, F["share"]].astype(float); T = sum(f * L.tree_sum(M, X) * (s if e else 1.) for e, f, M in F["models"]); B = np.nan_to_num(shape(F, X, range(X.shape[1]))).astype(np.float32); Q = np.hstack([B, SF.place(ti, X[:, F["own"]])]); silu = lambda x: x / (1 + np.exp(-x)); _, g = np.unique(ti, return_inverse=True); c = np.bincount(g); P = 0.
    for n in F["nets"]: h = silu(Q @ n["a"] + n["ab"]); m = np.zeros((len(c), h.shape[1]), np.float32); np.add.at(m, g, h); h = silu(np.hstack([h, (m / c[:, None].astype(np.float32))[g]]) @ n["b"] + n["bb"]) @ n["c"] + n["cb"]; P = P + (h[:, 0] + s * h[:, 1]) / len(F["nets"])
    return (T, P) if parts else .5 * T + .5 * P
SLACK, WIDTH, KNOWN, ALIKE, ODD = .5, 1.5, .8, .7, 1      # what still counts as looking like the numbers it learned from (at 45 moments of 2024-2026 no input was odd)
def looks(F, X, p, q):      # do these numbers on open interest and accounts look like the ones F learned from? X: rows of many decisions, p: forecasts with them, q: without
    a = F["share"] + 1; lo, hi, wl, wh = F["usual"]; z = shape(F, X, range(a, X.shape[1])); known = np.isfinite(z[:, [0, 15]]).all(1).mean(); m = np.nanmedian(z, 0); w = np.nanquantile(z, .9, 0) - np.nanquantile(z, .1, 0); odd = ~((m >= lo - SLACK) & (m <= hi + SLACK) & (w >= wl / WIDTH) & (w <= wh * WIDTH)); like = np.corrcoef(p, q)[0, 1]; return dict(used=bool(known >= KNOWN and odd.sum() <= ODD and like >= ALIKE), known=known, odd=[F["names"][a + i] for i in np.where(odd)[0]], like=like, median=m, width=w)
def embed(path, out, name):      # name: Second (with open interest) or Plain
    b = open(path, "rb").read(); F = read(path); p = b + b"\0" * (-len(b) % 8); w = [f"0x{x:x}" for x in struct.unpack(f"<{len(p) // 8}Q", p)]; to = pd.Timestamp(F["to"], unit="s")
    open(out, "w").write(f"// The second engine's models ({len(F['names'])} inputs), fitted on data to {to:%Y-%m-%d %H:%M} UTC. Generated by strategy/learn2.py. Do not edit.\nconstexpr size_t k{name}Bytes = {len(b)};\nconst uint64_t k{name}Words[] = {{\n" + "".join(",".join(w[i:i + 8]) + ",\n" for i in range(0, len(w), 8)) + "};\n"); print(out, len(b), "bytes, learned to", to)
if __name__ == "__main__":
    if sys.argv[1] == "fit": fit_trees(sys.argv[2], sys.argv[4], int(sys.argv[5])) if sys.argv[3] == "trees" else fit_net(sys.argv[2], int(sys.argv[4]))
    elif sys.argv[1] == "embed": embed(*sys.argv[2:5])
    else:
        import lightgbm as lgb, jax.numpy as jnp
        end = sys.argv[2]; F = write(end, sys.argv[3]); Z, X = SF.table(end); ti = Z["ti"]; k = np.where(ti >= ti.max() - 24 * 10)[0]; x = np.asarray(X[k]); t = ti[k]; T, P = predict(F, x, t, True); s = x[:, SF.SHARE]; want = np.mean([lgb.Booster(model_file=name(end, f"{l}{h}.txt")).predict(x) * (24 / h) ** .5 * (s if l == "e" else 1.) for l, h in TREES], 0); print("trees: largest difference from LightGBM", np.abs(want - T).max(), "spread", want.std()); N = [np.load(name(end, f"net{q}.npz")) for q in NETS]; R = np.hstack([SF.place(t, x[:, N[0]["own"][q:q + 10]]) for q in range(0, len(N[0]["own"]), 10)]); SF.TI[0] = t; i = np.arange(len(k)); a, b, d, m = SF.dense(x, R, i, N[0]["K"], np.float32); w = 0.
        for n in N: o = np.asarray(SF.net({q: jnp.asarray(n[q]) for q in ("a", "ab", "b", "bb", "c", "cb")}, jnp.asarray(d), jnp.asarray(m)))[a, b] * n["sd"]; w = w + np.mean([SF.daily(o[:, SF.HS.index(h)], h) for h in SF.OUT] + [SF.daily(o[:, 5 + SF.HS.index(h)], h) * s for h in SF.OUT], 0) / len(N)
        print("networks: largest difference from the fit", np.abs(w - P).max(), "spread", w.std())
