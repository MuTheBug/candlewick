"""The models the app uses from 0.25.0 on (fifteenth search, PROTOCOL15.md), fitted once more on every outcome known at the end of the data: four of boosted trees, one more for what lies beyond four usual moves, four small networks. Written as one small file of plain numbers, read by src/auto/learned.cpp.
NOOI=1: the same without open interest and accounts, to fall back on when Bybit's do not look like the ones learned from.
usage: UNI=all DATA=data/new END=2026-12-22 [NOOI=1] learn3.py fit qm_y8|qn_y8|qm_y12|qn_y12|jump|net0|net1|net2|net3      -> data/models/final[_plain]_<END>_<name>.txt|.npz (a minute or two each)
       ... learn3.py write OUT | learn3.py embed IN OUT NAME"""
import os, sys, struct, time, zlib; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, second_fit as SF, learn as L, rounds.z10 as Z10, rounds.z21 as Z21
END, D, PLAIN = Z10.END, SF.D, bool(os.environ.get("NOOI")); TREES = [("qm_y8", 8, 2), ("qn_y8", 8, 3), ("qm_y12", 12, 2), ("qn_y12", 12, 3)]; NETS = range(4); OUT = (8, 12, 24); name = lambda x: f"{D}/models/final{'_plain' if PLAIN else ''}_{END}_{x}"
def fit(n):      # as z21.py, z40.py and z10.py fit them every month, on everything known at END
    t = time.time(); Z, X = SF.table(END); ti, s = Z["ti"], SF.row(END)
    if n.startswith("net"):
        P, N = Z10.inputs(Z21.GR, Z); SF.TI[0] = ti; Y = np.stack([SF.label(Z, "y", h) for h in SF.HS] + [SF.label(Z, "e", h) for h in SF.HS], 1).astype(np.float32); X, R, same = Z10.seen(Z, P, N, "place"); tr = np.where(ti < s - 50)[0]; K = SF.knots(X[tr[:: max(1, len(tr) // 60000)]]); sd = np.nanstd(Y[tr], 0); t1, p1, x1, m1 = SF.rows_of(X, R, tr, K); Q = SF.fit_net_rows(x1, t1, p1, m1, Y[tr] / sd, int(n[3:]), **{**SF.NET, "epochs": 3}); np.savez(name(n) + ".npz", knots=K, sd=sd, same=same, names=np.array(N), **{k: np.asarray(v) for k, v in Q.items()})
    else:
        import lightgbm as lgb, rounds.z40 as Z40
        h, sd = (24, 2) if n == "jump" else {a: (b, c) for a, b, c in TREES}[n]; y = Z40.label(Z, "x") if n == "jump" else SF.label(Z, "y", h); PAR = {**Z21.PAR, "seed": sd, "bagging_seed": sd + 100, "feature_fraction_seed": sd + 200, **(dict(learning_rate=.03, num_leaves=15) if n == "jump" else {})}; full = lgb.Dataset(Z21.F(int(END[:4])), params=PAR).construct(); tr = np.where((ti < s - h - 2) & np.isfinite(y))[0]; sub = full.subset(tr).construct(); sub.set_label(y[tr]); lgb.train(PAR, sub, 200).save_model(name(n) + ".txt")
    print(n, "without open interest" if PLAIN else "", len(tr), "rows", round(time.time() - t), "s", flush=True)
def crowd(names): return [i for i, n in enumerate(names) if "open" in n or "accounts" in n]      # the readings of open interest and accounts
def spread(b, ti):      # of each hour: the middle and the 10-90% width among its coins, of readings in their usual shape; hours with fewer than 5 coins left out
    g = pd.DataFrame(b).groupby(ti); n = g.count().values >= 5; m, w = g.median().values, (g.quantile(.9) - g.quantile(.1)).values; return np.where(n, m, np.nan), np.where(n, w, np.nan), np.sort(np.unique(ti))
def shape(q, x): return np.where(np.isfinite(x), np.interp(x, *q) if len(q[0]) > 1 else 0., np.nan)      # one reading in its usual shape; missing stays missing
def write(out):
    import lightgbm as lgb
    from scipy.special import ndtri
    Z, _ = SF.table(END); P, names = Z10.inputs(Z21.GR, Z); names = [str(n) for n in names]; ti = Z["ti"]; to = int(pd.Timestamp(END).timestamp()); o = bytearray(b"CWLEARN3") + struct.pack("<qI", to, len(names))
    for n in names: o += struct.pack("<B", len(n)) + n.encode()
    o += struct.pack("<I", len(TREES) + 1)
    for n, h, w in [(n, h, .5 * (24 / h) ** .5 / len(TREES)) for n, h, _ in TREES] + [("jump", 24, 1.)]:      # half of the forecast from the trees, half from the networks, and what the jump model adds
        T = lgb.Booster(model_file=name(n) + ".txt").dump_model()["tree_info"]; o += struct.pack("<dI", w, len(T))
        for t in T: o += L.packed(t)
    N = [np.load(name(f"net{s}") + ".npz") for s in NETS]; same = N[0]["same"]; own = np.where(~same)[0]; h1, h2 = N[0]["a"].shape[1], N[0]["b"].shape[1]; o += struct.pack("<IIIII", len(N), int(same.sum()), len(own), h1, h2); assert all((n["same"] == same).all() and n["a"].shape == (len(names), h1) for n in N)
    def knots(K, j): kj, ix = np.unique(K, return_index=True); g = ndtri(np.linspace(.002, .998, len(K))).astype(np.float32); return struct.pack("<BI", j, len(kj)) + kj.astype("<f4").tobytes() + g[ix].astype("<f4").tobytes()
    assert all((n["knots"] == N[0]["knots"]).all() for n in N)
    for q, j in enumerate(np.where(same)[0]): o += knots(N[0]["knots"][:, q], j)
    o += bytes(own.astype(np.uint8))
    for n in N:
        f = np.zeros(10); f[[SF.HS.index(h) for h in OUT]] = [(24 / h) ** .5 / len(OUT) * .5 / len(N) for h in OUT]; f = f * n["sd"]      # the three outputs that count, already put together
        for x in (n["a"], n["ab"], n["b"], n["bb"], n["c"] @ f, [n["cb"] @ f]): o += np.asarray(x).astype("<f4").tobytes()
    C = crowd(names); o += struct.pack("<I", len(C))
    if C:      # what is usual of open interest and accounts, by quarter since 2022: the lowest and the highest middle, the narrowest and the widest spread of the coins (means over the hours of a quarter)
        k = np.where((ti >= SF.row("2022-01-01")) & ((ti + 1) % 24 == 0))[0]; X = Z10.take(P, k)[:, C]; tr = np.random.default_rng(0).choice(np.where(ti < SF.row(END))[0], 60000, replace=False); K = SF.knots(Z10.take(P, np.sort(tr))[:, C]); b = []
        for q, j in enumerate(C): e = knots(K[:, q], j); o += e; n = (len(e) - 5) // 8; v = np.frombuffer(e, "<f4", 2 * n, 5); b.append(shape((v[:n], v[n:]), X[:, q]))
        m, w, u = spread(np.stack(b, 1), ti[k]); t = SF.T0 + pd.to_timedelta(u + 1, unit="h"); y = np.asarray(t.year * 4 + (t.month - 1) // 3); m, w = (pd.DataFrame(x).groupby(y).mean().values for x in (m, w)); o += np.stack([m.min(0), m.max(0), w.min(0), w.max(0)]).astype("<f4").tobytes()
    o += struct.pack("<I", zlib.crc32(bytes(o))); open(out, "wb").write(o); print(out, len(o), "bytes, learned to", pd.Timestamp(to, unit="s"), len(names), "readings", len(C), "of them on open interest and accounts"); return read(out)
def read(path):
    b = open(path, "rb").read(); assert b[:8] == b"CWLEARN3" and struct.unpack("<I", b[-4:])[0] == zlib.crc32(b[:-4]); at = 8; to, ni = struct.unpack_from("<qI", b, at); at += 12; names, M, N = [], [], []
    def take(*s): nonlocal at; k = int(np.prod(s)); x = np.frombuffer(b, "<f4", k, at).reshape(s); at += 4 * k; return x
    def knots(n):
        nonlocal at; o = []
        for _ in range(n): j, k = struct.unpack_from("<BI", b, at); at += 5; o.append((j, take(k), take(k)))
        return o
    for _ in range(ni): k = b[at]; names.append(b[at + 1:at + 1 + k].decode()); at += 1 + k
    nm, = struct.unpack_from("<I", b, at); at += 4
    for _ in range(nm): f, nt = struct.unpack_from("<dI", b, at); at += 12; T, at = L.unpacked(b, at, nt); M.append((f, T))
    nn, ns, no, h1, h2 = struct.unpack_from("<IIIII", b, at); at += 20; same = knots(ns); own = np.frombuffer(b, "u1", no, at).astype(int); at += no
    for _ in range(nn): N.append(dict(a=take(ni, h1), ab=take(h1), b=take(2 * h1, h2), bb=take(h2), c=take(h2), cb=take(1)))
    nc, = struct.unpack_from("<I", b, at); at += 4; look = knots(nc); usual = take(4, nc) if nc else np.zeros((4, 0)); assert at == len(b) - 4; return dict(to=to, names=names, models=M, same=same, own=own, nets=N, look=look, usual=usual)
def predict(F, X, hi, parts=False):      # X: [row, F's readings], rows of whole hours (every coin looked at then) in the order of the hours hi -> a day's move beyond the market, in daily volatilities of the coin
    T = sum(f * L.tree_sum(M, X) for f, M in F["models"]); _, g, c = np.unique(hi, return_inverse=True, return_counts=True); B = np.stack([np.nan_to_num(shape(q, X[:, j])) for j, *q in F["same"]], 1).astype(np.float32); Q = np.hstack([B, SF.place(hi, X[:, F["own"]])]); silu = lambda x: x / (1 + np.exp(-x)); P = 0.
    for n in F["nets"]: h = silu(Q @ n["a"] + n["ab"]); m = np.zeros((len(c), h.shape[1]), np.float32); np.add.at(m, g, h); P = P + silu(np.hstack([h, (m / c[:, None].astype(np.float32))[g]]) @ n["b"] + n["bb"]) @ n["c"] + n["cb"][0]
    return (T, P) if parts else T + P
SLACK, WIDTH, KNOWN, ALIKE, ODD = .5, 1.5, .8, .7, 3      # what still counts as looking like the numbers it learned from
def looks(F, X, hi, p, q):      # do these numbers on open interest and accounts look like the ones F learned from? X: F's readings at the hours hi (as in predict), p: forecasts with them, q: without
    b = np.stack([shape(k, X[:, j]) for j, *k in F["look"]], 1); m, w, _ = spread(b, hi); m, w = np.nanmean(m, 0), np.nanmean(w, 0); lo, hi_, wl, wh = F["usual"]; n = [F["names"][j] for j, *_ in F["look"]]; a = [n.index("open interest 1h"), n.index("accounts long")]; known = np.isfinite(b[:, a]).all(1).mean(); odd = ~((m >= lo - SLACK) & (m <= hi_ + SLACK) & (w >= wl / WIDTH) & (w <= wh * WIDTH)); like = np.corrcoef(p, q)[0, 1]; return dict(used=bool(known >= KNOWN and odd.sum() <= ODD and like >= ALIKE), known=known, odd=[n[i] for i in np.where(odd)[0]], like=like, middle=m, width=w)
def embed(path, out, what):      # what: Full (with open interest) or Plain
    b = open(path, "rb").read(); F = read(path); p = b + b"\0" * (-len(b) % 8); w = [f"0x{x:x}" for x in struct.unpack(f"<{len(p) // 8}Q", p)]; to = pd.Timestamp(F["to"], unit="s")
    open(out, "w").write(f"// The learned engine's models ({len(F['names'])} readings), fitted on data to {to:%Y-%m-%d %H:%M} UTC. Generated by strategy/learn3.py. Do not edit.\nconstexpr size_t k{what}Bytes = {len(b)};\nconst uint64_t k{what}Words[] = {{\n" + "".join(",".join(w[i:i + 8]) + ",\n" for i in range(0, len(w), 8)) + "};\n"); print(out, len(b), "bytes, learned to", to)
def check(F):      # against LightGBM and the networks as they were fitted, on the last ten days
    import lightgbm as lgb, jax.numpy as jnp, rounds.z43 as Z43
    Z, _ = SF.table(END); P, _ = Z10.inputs(Z21.GR, Z); ti = Z["ti"]; k = np.where(ti >= ti.max() - 240)[0]; X = Z10.take(P, k); t = ti[k]; T, Q = predict(F, X, t, True); want = .5 * np.mean([SF.daily(lgb.Booster(model_file=name(n) + ".txt").predict(X), h) for n, h, _ in TREES], 0) + lgb.Booster(model_file=name("jump") + ".txt").predict(X); print("trees: largest difference", np.abs(want - T).max(), "of", want.std()); w = 0.
    for s in NETS:
        n = np.load(name(f"net{s}") + ".npz"); _, at = np.unique(t, return_index=True); g, p, (H, C) = SF.seat(t); x = np.zeros((H, C, X.shape[1]), np.float32); m = np.zeros((H, C), np.float32); x[g, p] = np.hstack([SF.bell(X[:, n["same"]], n["knots"]), Z43.places(X[:, ~n["same"]].astype(np.float32), np.r_[at, len(t)])]); m[g, p] = 1; o = np.asarray(SF.net({q: jnp.asarray(n[q]) for q in ("a", "ab", "b", "bb", "c", "cb")}, jnp.asarray(x), jnp.asarray(m)))[g, p] * n["sd"]; w = w + .5 * np.mean([SF.daily(o[:, SF.HS.index(h)], h) for h in OUT], 0) / len(NETS)
    print("networks: largest difference", np.abs(w - Q).max(), "of", w.std(), "| share of the networks in the whole", round(float(np.corrcoef(w, T + Q)[0, 1]), 3))
if __name__ == "__main__":
    if sys.argv[1] == "fit": fit(sys.argv[2])
    elif sys.argv[1] == "embed": embed(*sys.argv[2:5])
    else: check(write(sys.argv[2]))
